#!/usr/bin/python3
from pathlib import Path


import gi

gi.require_version("Gtk", "3.0")
gi.require_version("WebKit2", "4.1")
from gi.repository import GLib, Gtk, WebKit2
from telefonia import Telefono

window = Gtk.Window(title="78P01 · Anteprima console")
area = window.get_screen().get_monitor_workarea(0)
height = min(800, area.height - 100)
window.set_default_size(height * 9 // 16, height)
window.set_position(Gtk.WindowPosition.CENTER)
window.connect("destroy", Gtk.main_quit)
manager = WebKit2.UserContentManager()
manager.register_script_message_handler("telefono")
view = WebKit2.WebView.new_with_user_content_manager(manager)
stack = Gtk.Stack()
stack.add_named(view, "home")
dialer = Telefono()
stack.add_named(dialer, "telefono")
def home(*_):
    stack.set_visible_child_name("home")
    view.grab_focus()

def show_phone(*_):
    stack.set_visible_child_name("telefono")
    dialer.number.grab_focus()

manager.connect("script-message-received::telefono", show_phone)
dialer.back.connect("clicked", home)
def shortcut(_, event):
    if event.keyval == 65307 and stack.get_visible_child_name() == "telefono":
        home()
        return True
    return False
window.connect("key-press-event", shortcut)
window.add(stack)
view.load_uri(Path(__file__).with_name("index.html").resolve().as_uri())
window.show_all()
view.grab_focus()
Gtk.main()
