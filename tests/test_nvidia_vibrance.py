import importlib.util
from pathlib import Path
from unittest import TestCase, main
from unittest.mock import patch

spec = importlib.util.spec_from_file_location(
    'nvfilter', Path(__file__).resolve().parents[1] / "scripts/nvidia_vibrance.py")
nv = importlib.util.module_from_spec(spec)
spec.loader.exec_module(nv)


class App:
    def __init__(self, active=False):
        self.active = active
        self.writes = []
        self.sequence = []
        self.decline = False
        self.delay = False
        self.pid = 24

    def ready(self):
        return True

    def call(self, name, **args):
        if name == 'get_current_game_info':
            return dict(running=True, processId=self.sequence.pop(0) if self.sequence else self.pid)
        if name == 'get_status':
            return dict(rtxDvc=self.active)
        if name != 'configure_filters':
            raise AssertionError(name)
        self.writes.append(args)
        if self.decline:
            raise nv.Declined()
        if not self.delay:
            self.active = args['enable']


def send(app, mode, focused=lambda _: True):
    return nv.request(app, 24, mode, focused, lambda _: None)


class VibranceTests(TestCase):
    def test_toggle(self):
        app = App()
        for mode, result in [('status', nv.OFF), ('on', nv.ON), ('on', nv.ON),
                             ('status', nv.ON), ('off', nv.OFF), ('off', nv.OFF)]:
            self.assertEqual(send(app, mode), result)
        self.assertEqual(app.writes, [dict(filter='rtx_dvc', enable=True),
                                      dict(filter='rtx_dvc', enable=False)])

    def test_foreground_and_game_both_required(self):
        for sequence in ([0], [24, 31], [None]):
            app = App()
            app.sequence = list(sequence)
            self.assertEqual(send(app, "on"), nv.FOCUS)
            self.assertFalse(app.writes)
        app = App()
        focus = iter([True, True, True, False])
        self.assertEqual(send(app, "on", lambda _: next(focus)), nv.FOCUS)
        self.assertFalse(app.writes)

    def test_concurrent_switch_is_not_confirmation(self):
        app = App()
        app.sequence = [24, 24, 24, 37]
        self.assertEqual(send(app, "on"), nv.UNCERTAIN)
        self.assertEqual(len(app.writes), 1)

    def test_no_blind_toggle(self):
        for value in ('false', 1, None):
            app = App(value)
            self.assertEqual(send(app, 'on'), nv.UNSUPPORTED)
            self.assertFalse(app.writes)

    def test_ack_is_not_proof(self):
        app = App()
        app.delay = True
        self.assertEqual(send(app, 'on'), nv.UNCERTAIN)
        self.assertEqual(len(app.writes), 1)

    def test_refusal(self):
        app = App()
        app.decline = True
        with self.assertRaises(nv.Declined):
            send(app, 'on')
        self.assertEqual(len(app.writes), 1)

    def test_not_installed_or_untrusted(self):
        with patch.object(nv.sys, 'platform', 'win32'), patch.object(nv.os, 'getppid', return_value=24), \
                patch.object(nv, 'foreground', return_value=True), patch.object(nv, 'Overlay') as bridge:
            self.assertEqual(nv.main(['on', '42']), nv.FOCUS)
            with patch.object(nv, 'installed_server', return_value=None):
                self.assertEqual(nv.main(['on', '24']), nv.ABSENT)
            with patch.object(nv, 'installed_server', return_value=Path('app')), \
                    patch.object(nv, 'signed', return_value=False):
                self.assertEqual(nv.main(['on', '24']), nv.UNTRUSTED)
            bridge.assert_not_called()

    def test_delayed_recognition_and_inactive_window(self):
        app = App(True)
        app.sequence = [None, 24, 24]
        self.assertEqual(send(app, "status", lambda _: False), nv.ON)
        self.assertEqual(send(app, "off", lambda _: False), nv.FOCUS)
        app.pid = 95
        self.assertEqual(send(app, "status"), nv.FOCUS)
        self.assertFalse(app.writes)

    def test_no_automatic_enable(self):
        app = App()
        self.assertEqual(send(app, "status"), nv.OFF)
        self.assertEqual(send(app, "enable-all"), nv.UNSUPPORTED)
        app.ready = lambda: False
        self.assertEqual(send(app, "on"), nv.UNSUPPORTED)
        self.assertFalse(app.writes)


if __name__ == "__main__":
    main()
