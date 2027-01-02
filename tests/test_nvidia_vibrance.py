import importlib.util
from pathlib import Path
from unittest import TestCase, main
from unittest.mock import patch
import io
import json
import queue
import time
from types import SimpleNamespace

spec = importlib.util.spec_from_file_location(
    'nvfilter', Path(__file__).resolve().parents[1] / "scripts/nvidia_vibrance.py")
nv = importlib.util.module_from_spec(spec)
spec.loader.exec_module(nv)


class ReadHdr(TestCase):
    def test_read_only_bound_to_pid(self):
        class Reporting(App):
            def call(self, name, **args):
                if name == "get_status":
                    return {"rtxHdr": self.active, "rtxDvc": not self.active}
                return super().call(name, **args)
        app = Reporting()
        self.assertEqual(nv.hdr_status(app, 24), nv.OFF)
        app.active = True
        self.assertEqual(nv.hdr_status(app, 24), nv.ON)
        app.sequence = [24, 25]
        self.assertEqual(nv.hdr_status(app, 24), nv.FOCUS)
        self.assertEqual(nv.hdr_status(app, 25), nv.FOCUS)
        self.assertEqual(nv.hdr_status(App(), 24), nv.UNSUPPORTED)
        self.assertEqual(app.writes, [])

    def test_hdr_read_does_not_relax_write_guard(self):
        with patch.object(nv.sys, "platform", "win32"), patch.object(nv.os, "getppid", return_value=25), patch.object(nv, "installed_server") as probe:
            for op in ("on", "off", "status"):
                self.assertEqual(nv.main([op, "24"]), nv.FOCUS)
            probe.assert_not_called()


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
    def read_response(self, **response):
        api = nv.Overlay(None)
        api.inbox = queue.Queue()
        api.inbox.put(json.dumps(dict(id=1, **response)))
        api.proc = SimpleNamespace(stdin=io.BytesIO())
        api.seq = 0
        api.deadline = time.monotonic() + 3
        with patch.object(nv.sys, "platform", "win32"), patch.object(nv.os, "getppid", return_value=24), \
                patch.object(nv, "installed_server", return_value="app"), patch.object(nv, "signed", return_value=True), \
                patch.object(nv, "Overlay") as bridge:
            bridge.return_value.__enter__.return_value = api
            api.ready = lambda: True
            out = nv.main(["status", "24"])
            self.assertEqual(api.seq, 1)
            self.assertNotIn(b'configure_filters', api.proc.stdin.getvalue())
            return out

    def test_rate_limit_is_not_denied(self):
        self.assertEqual(self.read_response(error=dict(code=-32029,
            message="Rate limited: too many tool calls. Try again in 6s.")), nv.WAIT_BASE + 6)
        self.assertEqual(self.read_response(error=dict(code=-32029)), nv.WAIT_BASE + 30)

    def test_tool_error_and_fraction(self):
        result = dict(isError=True, content=[dict(text="Too many requests. Retry after 1200 ms")])
        self.assertEqual(self.read_response(result=result), nv.WAIT_BASE + 2)

    def test_unknown_and_actual_denial(self):
        self.assertEqual(self.read_response(error=dict(code=-32603, message="Internal error")), nv.UNCERTAIN)
        self.assertEqual(self.read_response(error=dict(code=-1, message="Permission denied")), nv.REFUSED)
        self.assertEqual(self.read_response(result=dict(isError=True, content=[dict(text="Access denied")])), nv.REFUSED)

    def test_rate_limit_after_change_does_not_replay(self):
        app = App()
        original = app.call
        def limited(name, **args):
            if app.writes:
                raise nv.Throttled(6)
            return original(name, **args)
        app.call = limited
        with self.assertRaises(nv.Throttled):
            send(app, "on")
        app.call = original
        self.assertEqual(send(app, "status"), nv.ON)
        self.assertEqual(len(app.writes), 1)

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
