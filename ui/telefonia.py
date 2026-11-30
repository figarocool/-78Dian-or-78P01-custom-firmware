"""Controlli voce per il servizio Linux ModemManager sul bus di sistema."""
import re

from pathlib import Path

from gi.repository import Gdk, Gio, GLib, Gtk

SERVICE = "org.freedesktop.ModemManager1"
ROOT = "/org/freedesktop/ModemManager1"
VOICE = SERVICE + ".Modem.Voice"
CALL = SERVICE + ".Call"
MODEM = SERVICE + ".Modem"
FLAGS = Gio.DBusCallFlags.NONE


class Telefono(Gtk.Box):
    def __init__(self):
        super().__init__(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        self.bus = Gio.bus_get_sync(Gio.BusType.SYSTEM)
        self.set_name("dialer")
        css = Gtk.CssProvider()
        css.load_from_path(str(Path(__file__).with_name("telefono.css")))
        Gtk.StyleContext.add_provider_for_screen(Gdk.Screen.get_default(), css, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)
        head = Gtk.Box(spacing=10)
        self.back = Gtk.Button(label="‹  Home")
        head.pack_start(self.back, False, False, 0)
        head.pack_start(Gtk.Label(label="Telefono"), False, False, 0)
        self.pack_start(head, False, False, 0)
        self.modems = Gtk.ComboBoxText()
        self.pack_start(self.modems, False, False, 0)
        self.modems.set_no_show_all(True)
        display = Gtk.Box()
        self.number = Gtk.Entry(placeholder_text="Numero", xalign=0.5)
        display.pack_start(self.number, True, True, 0)
        erase = Gtk.Button(label="⌫")
        erase.set_tooltip_text("Cancella ultima cifra")
        erase.connect('clicked', lambda *_: self.number.set_text(self.number.get_text()[:-1]))
        display.pack_start(erase, False, False, 0)
        self.pack_start(display, True, False, 0)
        grid = Gtk.Grid(column_homogeneous=True, row_homogeneous=True, column_spacing=3, row_spacing=3)
        keys = zip("123456789*0#", ("", "ABC", "DEF", "GHI", "JKL", "MNO", "PQRS", "TUV", "WXYZ", "", "+", ""))
        for i, (digit, letters) in enumerate(keys):
            key = Gtk.Button()
            label = Gtk.Label()
            label.set_markup(f'<span size="xx-large">{digit}</span>\n<span size="small">{letters}</span>')
            key.add(label)
            key.connect('clicked', lambda _, d=digit: self.number.set_text(self.number.get_text()+d))
            if digit == "0":
                hold = Gtk.GestureLongPress.new(key)
                def plus(gesture, *_):
                    gesture.set_state(Gtk.EventSequenceState.CLAIMED)
                    self.number.set_text(self.number.get_text()+"+")
                hold.connect("pressed", plus)
                self.zero_hold = hold
            grid.attach(key, i % 3, i // 3, 1, 1)
        self.pack_start(grid, True, True, 0)
        row = Gtk.Box(spacing=4)
        self.pack_start(row, False, False, 0)
        self.buttons = []
        for label, action in [('Chiama', self.dial), ('Rispondi', self.answer), ('Riaggancia', self.hangup)]:
            button = Gtk.Button(label=label)
            button.connect('clicked', action)
            row.pack_start(button, True, True, 0)
            self.buttons.append(button)
        self.buttons[0].set_name("call")
        self.status = Gtk.Label()
        self.pack_start(self.status, False, False, 0)
        self.devices = {}
        self.calls = {}
        self.busy = self.polling = False
        self.error = ''
        self.number.connect('changed', lambda *_: self.update())
        self.modems.connect('changed', lambda *_: self.update())
        self.refresh()
        self.timer = GLib.timeout_add_seconds(1, self.refresh)
        self.connect('destroy', lambda *_: GLib.source_remove(self.timer))

    def refresh(self):
        if not self.polling:
            self.polling = True
            self.bus.call(SERVICE, ROOT, 'org.freedesktop.DBus.ObjectManager',
                          'GetManagedObjects', None, None, FLAGS, 3000, None, self.received)
        return True

    def received(self, bus, result):
        self.polling = False
        try:
            objects, = bus.call_finish(result).unpack()
        except GLib.Error:
            objects = {}
        devices = {p: obj[MODEM].get('Model') or p for p,obj in objects.items() if VOICE in obj and MODEM in obj}
        if devices != self.devices:
            selected = self.modems.get_active_id()
            self.devices = devices
            self.modems.set_visible(len(devices)>1)
            self.modems.remove_all()
            for path, name in devices.items():
                self.modems.append(path, name)
            if selected in devices:
                self.modems.set_active_id(selected)
            elif len(devices) == 1:
                self.modems.set_active(0)
        self.calls = {p: [(c, objects.get(c, {}).get(CALL, {}).get('State', 0))
                          for c in objects[p][VOICE].get('Calls', [])] for p in devices}
        self.update()

    def update(self):
        path = self.modems.get_active_id()
        calls = self.calls.get(path, [])
        self.incoming = next((c for c,s in calls if s in (3,6)), None)
        self.active = next((c for c,s in calls if s in (1,2,3,4,5,6)), None)
        valid = re.fullmatch(r'\+?[0-9]{1,15}', self.number.get_text().strip())
        for button, enabled in zip(self.buttons, (path and valid and not self.active, self.incoming, self.active)):
            button.set_sensitive(bool(enabled) and not self.busy)
        status = 'Modem voce Linux non disponibile'
        if self.devices and not path:
            status = 'Seleziona il modem'
        elif path:
            status = 'Chiamata in arrivo' if self.incoming else 'Chiamata in corso' if self.active else 'Modem voce disponibile'
        self.status.set_text(self.error or status)

    def invoke(self, path, interface, method, args=None, callback=None):
        self.busy = True
        self.error = ''
        self.update()
        def done(bus, result):
            try:
                reply = bus.call_finish(result).unpack()
            except GLib.Error as exc:
                self.error = exc.message
            else:
                if callback:
                    callback(*reply)
                    return
            self.busy = False
            self.refresh()
        self.bus.call(SERVICE, path, interface, method, args, None, FLAGS, 30000, None, done)

    def dial(self, *_):
        number = self.number.get_text().strip()
        args = GLib.Variant('(a{sv})', ({'number': GLib.Variant('s', number)},))
        self.invoke(self.modems.get_active_id(), VOICE, 'CreateCall', args,
                    lambda path: self.invoke(path, CALL, 'Start'))

    def answer(self, *_):
        self.invoke(self.incoming, CALL, 'Accept')

    def hangup(self, *_):
        self.invoke(self.active, CALL, 'Hangup')
