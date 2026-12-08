#!/usr/bin/env python3
"""Offline tests for tacli's pure logic — no game, no wine, no instance.

Everything under test here is a function that turns a snapshot dict (the JSON the
fork writes) into a decision: which gadget a selector names, where to click a
listbox row, what to type, what the table says. Those are exactly the places a
wrong answer is expensive and silent — a click lands somewhere plausible and the
session drifts — and they are the only parts that can be checked without a
running game.

    python3 tools/test_tacli.py [-v]
"""

import atexit
import base64
import contextlib
import fnmatch
import hashlib
import io
import json
import ntpath
import os
import re
import shutil
import subprocess
import tempfile
import time
import types
import unittest
from unittest.mock import Mock, patch
from importlib.machinery import SourceFileLoader
from pathlib import Path

# The launches here are mocks: none of them is a run of the session's runs viewer (tools/tarun.py)
RUNS = tempfile.mkdtemp(prefix="tacli-test-runs-")
os.environ["TARUN_DIR"] = RUNS
atexit.register(shutil.rmtree, RUNS, ignore_errors=True)
tacli = SourceFileLoader("tacli", str(Path(__file__).with_name("tacli"))).load_module()


@contextlib.contextmanager
def refuses(case):
    """Assert the call dies, and keep its message off the test run's output."""
    with case.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()):
        yield


def gadget(**kw):
    """A gadget with the common fields filled in, overridable per test."""
    g = {"i": 1, "id": 1, "type": "button", "name": "B", "assoc": 0,
         "rect": [0, 0, 60, 20], "click": [30, 10], "active": 1, "attribs": 0,
         "help": "", "text": "", "stages": 0, "stage": 0, "quickkey": 0,
         "grayed": 0}
    g.update(kw)
    return g


def listbox(**kw):
    g = {"i": 1, "id": 2, "type": "listbox", "name": "L", "assoc": 5,
         "rect": [10, 20, 100, 50], "click": [60, 45], "active": 1,
         "attribs": 0x10, "help": "", "selected": 0, "top": 0, "maxtop": 0,
         "count": 0, "itemheight": 15, "rowpitch": 15, "items": []}
    g.update(kw)
    return g


def snapshot(gadgets, **kw):
    s = {"ok": True, "frame": 1, "surface": [640, 480], "gui": "TEST.GUI",
         "enter": "", "esc": "", "focus": "", "uichange": -1,
         "panel": [0, 0, 640, 480], "under": [], "gadgets": gadgets}
    s.update(kw)
    return s


class Kind(unittest.TestCase):
    """A button's stage count is what makes it a toggle, a cycle, or neither."""

    def test_stages_decide_the_kind(self):
        self.assertEqual(tacli._ui_kind(gadget(stages=0)), "button")
        self.assertEqual(tacli._ui_kind(gadget(stages=2)), "toggle")
        self.assertEqual(tacli._ui_kind(gadget(stages=3)), "cycle")

    def test_button2_is_still_a_button(self):
        self.assertEqual(tacli._ui_kind(gadget(type="button2", stages=2)), "toggle")

    def test_listbox_renders_as_list(self):
        self.assertEqual(tacli._ui_kind(listbox()), "list")


class Actionability(unittest.TestCase):
    """TA expresses "you cannot have this" two different ways; both must block."""

    def test_active_and_grayed_are_separate_refusals(self):
        self.assertIsNone(tacli._ui_blocked(gadget()))
        self.assertEqual(tacli._ui_blocked(gadget(active=0)), "inactive")
        self.assertEqual(tacli._ui_blocked(gadget(grayed=1)), "grayed out")

    def test_a_grayed_gadget_is_blocked_even_while_active(self):
        # ARMLAB1.GUI's IGPATCH reads exactly this live.
        self.assertEqual(tacli._ui_blocked(gadget(active=1, grayed=1)), "grayed out")

    def test_zero_sized_is_blocked(self):
        self.assertEqual(tacli._ui_blocked(gadget(rect=[0, 0, 0, 20])), "zero-sized")


class Selectors(unittest.TestCase):
    def setUp(self):
        self.snap = snapshot([
            gadget(i=1, name="TEXT"),
            gadget(i=2, name="TEXT", type="label"),
            gadget(i=3, name=""),
        ])

    def test_name_match_is_case_insensitive(self):
        self.assertEqual([g["i"] for g in tacli._ui_match(self.snap, "text")], [1, 2])

    def test_type_prefix_disambiguates(self):
        self.assertEqual([g["i"] for g in tacli._ui_match(self.snap, "button:TEXT")], [1])
        self.assertEqual([g["i"] for g in tacli._ui_match(self.snap, "label:TEXT")], [2])

    def test_index_selector_reaches_an_unnamed_gadget(self):
        # The scrollbar arrows have empty names; #index is the only way in.
        self.assertEqual([g["i"] for g in tacli._ui_match(self.snap, "#3")], [3])

    def test_absent_name_matches_nothing(self):
        self.assertEqual(tacli._ui_match(self.snap, "nope"), [])


class ItemIndex(unittest.TestCase):
    def setUp(self):
        self.lb = listbox(count=3, items=["Alpha", "Beta", "Gamma"])

    def test_by_text_is_case_insensitive(self):
        self.assertEqual(tacli._ui_item_index(self.lb, "beta"), 1)

    def test_by_index(self):
        self.assertEqual(tacli._ui_item_index(self.lb, "#2"), 2)

    def test_unknown_text_is_fatal(self):
        with refuses(self):
            tacli._ui_item_index(self.lb, "Delta")

    def test_out_of_range_index_is_fatal(self):
        with refuses(self):
            tacli._ui_item_index(self.lb, "#3")

    def test_duplicate_text_is_strict(self):
        dup = listbox(count=2, items=["Same", "Same"])
        with refuses(self):
            tacli._ui_item_index(dup, "Same")


class RowGeometry(unittest.TestCase):
    """Rows sit at a fixed pitch from the top, not spread over the height."""

    def test_first_row_is_two_pixels_below_the_top(self):
        lb = listbox(rect=[10, 20, 100, 50], rowpitch=15, count=3,
                     items=["a", "b", "c"])
        point, why = tacli._ui_row_click(lb, 0)
        self.assertIsNone(why)
        self.assertEqual(point, (60, 20 + 2 + 7))

    def test_rows_step_by_the_pitch(self):
        lb = listbox(rect=[10, 20, 100, 50], rowpitch=15, count=3,
                     items=["a", "b", "c"])
        self.assertEqual(tacli._ui_row_click(lb, 2)[0][1],
                         tacli._ui_row_click(lb, 0)[0][1] + 30)

    def test_scroll_offset_is_subtracted(self):
        lb = listbox(rect=[10, 20, 100, 50], rowpitch=15, top=2, count=5,
                     items=list("abcde"))
        self.assertEqual(tacli._ui_row_click(lb, 2), tacli._ui_row_click(
            listbox(rect=[10, 20, 100, 50], rowpitch=15, count=5,
                    items=list("abcde")), 0))

    def test_a_row_below_the_fold_is_refused_not_guessed(self):
        lb = listbox(rect=[10, 20, 100, 32], rowpitch=15, count=5,
                     items=list("abcde"))
        point, why = tacli._ui_row_click(lb, 4)
        self.assertIsNone(point)
        self.assertIn("scrolled out of view", why)

    def test_a_row_above_the_fold_is_refused(self):
        lb = listbox(rect=[10, 20, 100, 32], rowpitch=15, top=3, count=5,
                     items=list("abcde"))
        self.assertIsNone(tacli._ui_row_click(lb, 0)[0])

    def test_the_last_row_stays_inside_the_hit_box(self):
        # The box stops four pixels short of the bottom edge (0x4A3AE6).
        lb = listbox(rect=[10, 20, 100, 34], rowpitch=15, count=2, items=["a", "b"])
        point, why = tacli._ui_row_click(lb, 1)
        self.assertIsNone(why)
        self.assertLessEqual(point[1], 20 + 34 - 5)

    def test_unknown_pitch_is_refused_rather_than_estimated(self):
        lb = listbox(rowpitch=0, count=3, items=["a", "b", "c"])
        point, why = tacli._ui_row_click(lb, 0)
        self.assertIsNone(point)
        self.assertIn("row pitch", why)


def slider(**kw):
    g = {"i": 2, "id": 4, "type": "slider", "name": "S", "assoc": 9,
         "rect": [100, 50, 120, 16], "click": [160, 58], "active": 1,
         "attribs": 1, "help": "", "pos": 0, "range": 107, "knobsize": 10,
         "thick": 64, "horizontal": 1, "nomouse": 0, "value": 0}
    g.update(kw)
    return g


class SliderValue(unittest.TestCase):
    """pos is pixels, value is what the engine acts on; never confuse them."""

    def test_zero_is_zero(self):
        self.assertEqual(tacli._ui_slider_pos(slider(), 0), 0)

    def test_full_scale_lands_on_the_last_pixel(self):
        # value == thick must reach range-1, or the top of the scale is unreachable.
        self.assertEqual(tacli._ui_slider_pos(slider(), 64), 106)

    def test_the_inverse_round_trips(self):
        # The engine truncates on the way out, so ceil on the way in must not
        # undershoot: every value has to read back as itself.
        g = slider()
        rng, thick = g["range"], g["thick"]
        for v in range(thick + 1):
            pos = tacli._ui_slider_pos(g, v)
            self.assertEqual(pos * thick // (rng - 1), v, f"value {v}")

    def test_pos_never_leaves_the_track(self):
        g = slider()
        for v in range(g["thick"] + 1):
            self.assertTrue(0 <= tacli._ui_slider_pos(g, v) <= g["range"] - 1)


class SliderDrag(unittest.TestCase):
    """The knob moves one pixel per unit, so the release is the grab plus delta."""

    def test_horizontal_grab_lands_on_the_knob(self):
        g = slider(pos=20, knobsize=10, rect=[100, 50, 120, 16])
        grab, _ = tacli._ui_slider_drag(g, 20)
        self.assertEqual(grab, (100 + 20 + 1 + 5, 50 + 8))

    def test_release_is_the_grab_shifted_by_the_delta(self):
        g = slider(pos=20)
        grab, release = tacli._ui_slider_drag(g, 50)
        self.assertEqual(release[0] - grab[0], 30)
        self.assertEqual(release[1], grab[1])

    def test_vertical_starts_two_pixels_in_and_moves_in_y(self):
        g = slider(horizontal=0, pos=20, knobsize=10, rect=[100, 50, 16, 120])
        grab, release = tacli._ui_slider_drag(g, 10)
        self.assertEqual(grab, (100 + 8, 50 + 20 + 2 + 5))
        self.assertEqual(release[0], grab[0])
        self.assertEqual(release[1] - grab[1], -10)

    def test_no_movement_when_already_there(self):
        g = slider(pos=33)
        grab, release = tacli._ui_slider_drag(g, 33)
        self.assertEqual(grab, release)


class SliderBinding(unittest.TestCase):
    """A scrollbar is a slave of its list; only an unbound slider holds a value."""

    def test_a_matching_listbox_makes_it_a_scrollbar(self):
        snap = snapshot([listbox(assoc=9), slider(assoc=9)])
        self.assertEqual(tacli._ui_bound_list(snap, slider(assoc=9))["name"], "L")

    def test_an_unmatched_slider_is_a_value(self):
        snap = snapshot([listbox(assoc=1), slider(assoc=243)])
        self.assertIsNone(tacli._ui_bound_list(snap, slider(assoc=243)))

    def test_state_shows_the_value_not_the_pixels(self):
        self.assertEqual(tacli._ui_state(slider(pos=53, value=31)), "val=31/64")

    def test_a_rangeless_slider_says_so(self):
        self.assertIn("no value", tacli._ui_state(slider(value=None, pos=7)))


class Selectable(unittest.TestCase):
    """Two independent ways a row refuses the selection, from two engine sites."""

    def test_an_ordinary_row_is_selectable(self):
        lb = listbox(count=2, items=["a", "b"], separator=[0, 0])
        self.assertIsNone(tacli._ui_item_selectable(lb, 1))

    def test_a_separator_row_is_not(self):
        lb = listbox(count=2, items=["a", "b"], separator=[0, 1])
        self.assertIn("separator", tacli._ui_item_selectable(lb, 1))

    def test_a_disabled_row_is_not(self):
        lb = listbox(count=2, items=["a", "b"], separator=[0, 0], itemflags=[1, 0])
        self.assertIn("disabled", tacli._ui_item_selectable(lb, 1))

    def test_absent_flag_arrays_mean_no_objection(self):
        # Most screens have neither array; that is not a reason to refuse.
        self.assertIsNone(tacli._ui_item_selectable(
            listbox(count=1, items=["a"]), 0))


class TextTokens(unittest.TestCase):
    """No key tokens: a held shift capitalises everything behind it in a batch."""

    def test_no_shift_token_is_ever_emitted(self):
        for tok in tacli._ui_text_tokens("Claude"):
            self.assertNotIn("shift", tok)

    def test_letters_digits_and_punctuation_all_go_as_chars(self):
        self.assertEqual(tacli._ui_text_tokens("Ab9_-"),
                         ["char:A", "char:b", "char:9", "char:_", "char:-"])

    def test_space_keeps_its_key_token(self):
        self.assertEqual(tacli._ui_text_tokens(" "), ["space"])

    def test_non_ascii_is_refused(self):
        with refuses(self):
            tacli._ui_text_tokens("café")

    def test_fill_acknowledges_clearing_on_both_sides_of_the_caret(self):
        for caret in (0, 3, 6):
            with self.subTest(caret=caret):
                state = dict(text='abcdef', caret=caret, time=0)
                field = gadget(type='field', name='NICKNAME', text=state['text'], maxchars=32)

                def write(inst, tokens):
                    for key in tokens.split():
                        at, text = state['caret'], state['text']
                        if key == 'end':
                            state['caret'] = len(text)
                        elif key == 'backspace' and at:
                            state.update(text=text[:at-1] + text[at:], caret=at-1)
                        elif key == 'delete':
                            state['text'] = text[:at] + text[at+1:]
                        elif key.startswith('char:'):
                            state.update(text=text[:at] + key[5:] + text[at:], caret=at+1)

                def snap(*args, **kwargs):
                    return snapshot([dict(field, text=state['text'])])

                def sleep(seconds):
                    state['time'] += seconds

                args = tacli.build_parser().parse_args(['ui', 'fake', 'fill', 'NICKNAME', 'JOIN'])
                with patch.object(tacli, 'Instance', return_value=Mock()), \
                     patch.object(tacli, '_ui_resolve', return_value=(snap(), field)), \
                     patch.object(tacli, '_ui_click_gadget'), \
                     patch.object(tacli, '_ui_snapshot', snap), \
                     patch.object(tacli, '_write_tokens', write), \
                     patch.object(tacli.time, 'sleep', sleep), \
                     patch.object(tacli.time, 'time', lambda: state['time']), \
                     contextlib.redirect_stdout(io.StringIO()):
                    tacli.cmd_ui(args)
                self.assertEqual(state['text'], 'JOIN')


class Batching(unittest.TestCase):
    """The fork reads the token file in one bounded gulp, deletes it, and refuses a batch of more
    than Q_CAP events (tagpu_input.c)."""

    def test_every_batch_fits_the_forks_buffer(self):
        batches = tacli._key_batches(["backspace"] * 200)
        self.assertGreater(len(batches), 1)
        for b in batches:
            self.assertLessEqual(len(b) + 1, tacli.KEYS_BATCH)

    def test_no_token_is_lost_or_split(self):
        tokens = ["char:x"] * 300
        self.assertEqual(" ".join(tacli._key_batches(tokens)).split(), tokens)

    def test_hud_wheel_is_split_at_64_notches(self):
        self.assertEqual(tacli._dwheel_tokens(1, 2, 150),
                         ["dwheel:1,2,64", "dwheel:1,2,64", "dwheel:1,2,22"])
        self.assertEqual(tacli._dwheel_tokens(1, 2, -128), ["dwheel:1,2,-64"] * 2)
        self.assertEqual(tacli._dwheel_tokens(1, 2, -3), ["dwheel:1,2,-3"])


class HudSpot(unittest.TestCase):
    """Where `tacli hud click` aims: a pixel of the control's rect where the hit map, topmost
    first, finds the control itself."""
    LANE = {"key": "lane:1", "r": [100, 50, 140, 62]}

    def spot(self, *over):
        return tacli._hud_spot({"hits": {"at": [*over, self.LANE]}}, "lane:1", self.LANE["r"])

    def test_an_uncovered_centre_is_the_spot(self):
        self.assertEqual(self.spot(), (120, 56))

    def test_a_covered_centre_gives_the_nearest_uncovered_ring(self):
        back = {"key": "main", "r": [110, 50, 125, 62]}     # the lane's centre column, whole height
        x, y = self.spot(back)
        self.assertEqual((x, y), (125, 56))
        self.assertFalse(110 <= x < 125)

    def test_a_control_covered_everywhere_has_no_spot(self):
        self.assertIsNone(self.spot({"key": "toast", "r": [90, 40, 150, 70]}))
        self.assertEqual(tacli._dwheel_tokens(1, 2, 0), ["dwheel:1,2,0"])

    def test_events_are_counted_as_the_dll_parses_them(self):
        counts = {"pclick:10,20": 4, "prclick:1,2": 4, "dclick:3,4": 4, "click:5,6": 4,
                  "pmove:1,2": 1, "mouse:3,4": 1, "dmove:5,6": 1, "mouserel:-1,2": 1,
                  "wheel:+64": 64, "wheel:-3": 3, "tab": 2, "ctrl+d": 4, "ctrl+shift+a": 6,
                  "char:x": 1, "down:shift": 1, "up:lbutton": 1, "keydown:65": 1,
                  "mouselock": 1, "click": 2, "dblclick": 4, "dblpress": 2, "ddown:1,2": 2, "dup:3,4": 2,
                  "dwheel:5,6,-3": 4, "dwheel:5,6,0": 1}
        self.assertEqual({t: tacli._token_events(t) for t in counts}, counts)

    def test_no_batch_holds_more_events_than_the_dll_takes(self):
        tokens = ["wheel:+64"] * 70 + ["pclick:1,1"] * 3
        batches = tacli._key_batches(tokens)
        self.assertEqual(" ".join(batches).split(), tokens)
        self.assertEqual([sum(map(tacli._token_events, b.split())) for b in batches],
                         [tacli.KEYS_Q_CAP, 6 * 64 + 12])

    def test_a_token_over_the_cap_is_refused_before_anything_is_written(self):
        with tempfile.TemporaryDirectory() as d:
            inst = types.SimpleNamespace(name="k1", gamedir=Path(d), remote=None,
                                         running=lambda: True)
            err = io.StringIO()
            with contextlib.redirect_stderr(err), self.assertRaises(SystemExit):
                tacli._write_tokens(inst, "tab wheel:+5000")
            self.assertIn("5000 events, more than the 4096", err.getvalue())
            self.assertEqual(list(Path(d).iterdir()), [])


class KeyBatches(unittest.TestCase):
    """A local key batch is linked into place whole and waited for by its id (tagpu_input.c)."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.dir = Path(self.tmp.name)
        (self.dir / "log").mkdir()
        (self.dir / "log/tagpu.log").write_bytes(b"log: run R1 part 1 of tagpu.log, started\n")
        self.inst = types.SimpleNamespace(name="k1", gamedir=self.dir, remote=None,
                                          running=lambda: True)

    def game(self, stop, seen):
        """The DLL's half: take a batch file whole, delete it, answer its id in the log."""
        keys, log = self.dir / "tagpu_keys.txt", self.dir / "log/tagpu.log"
        while not stop.is_set():
            try:
                text = keys.read_text()
            except FileNotFoundError:
                time.sleep(0.001)
                continue
            keys.unlink()
            seen.append(text)
            bid, _, tokens = text.strip().partition(" ")
            with open(log, "ab") as f:
                f.write(f"input: batch {bid[1:]} done: {len(tokens.split())} events; engine "
                        f"{len(tokens.split())}, menu 0, dropped 0, untracked 0\n".encode())

    def test_two_drivers_each_get_every_batch_answered_whole(self):
        import threading
        stop, seen, bad = threading.Event(), [], []
        game = threading.Thread(target=self.game, args=(stop, seen))
        game.start()

        def driver(tag):
            for i in range(25):
                try:
                    got = tacli._write_tokens(self.inst, f"pmove:{tag},{i} pmove:{i},{tag}")
                    if got["events"] != 2:
                        bad.append(got)
                except SystemExit as e:
                    bad.append(e)

        drivers = [threading.Thread(target=driver, args=(t,)) for t in (1, 2)]
        for t in drivers:
            t.start()
        for t in drivers:
            t.join()
        stop.set()
        game.join()
        self.assertEqual(bad, [])
        self.assertEqual(len(seen), 50)
        self.assertTrue(all(re.fullmatch(r"#[0-9a-f]{12} pmove:\d+,\d+ pmove:\d+,\d+\n", t)
                            for t in seen))
        self.assertEqual(sorted(p.name for p in self.dir.iterdir()), ["log"])

    def stalled_game(self, stop, honour_abandon=True, progress=0):
        """The DLL's half for a batch the engine never consumes: taken, `progress` lines 0.1 s
        apart, then `waiting` until its abandon trigger appears, answered as tagpu_input.c
        does -- or never, a game that has stopped ticking."""
        keys, log = self.dir / "tagpu_keys.txt", self.dir / "log/tagpu.log"

        def line(text):
            with open(log, "ab") as f:
                f.write((text + "\n").encode())
        while not stop.is_set() and not keys.exists():
            time.sleep(0.001)
        if stop.is_set():
            return
        text = keys.read_text()
        keys.unlink()
        bid = text.split()[0][1:]
        line(f"input: batch {bid} taken: {text.split(' ', 1)[1].strip()}")
        for i in range(progress):
            time.sleep(0.1)
            line(f"input: batch {bid} progress: {i + 1}/{progress + 4} events consumed")
        abandon = self.dir / f"tagpu_keys.{bid}.abandon"
        while not stop.is_set():
            if honour_abandon and abandon.exists():
                abandon.unlink()
                line(f"input: batch {bid} ABANDONED: event 2/4 pclick:5,5 mouse=1 key=0; "
                     f"released 0x01")
                return
            line(f"input: batch {bid} waiting: event 2/4 pclick:5,5 delivered=1 mouse=1 key=0")
            time.sleep(0.05)

    def run_stalled(self, **game):
        import threading
        stop = threading.Event()
        dll = threading.Thread(target=self.stalled_game, args=(stop,), kwargs=game)
        dll.start()
        err = io.StringIO()
        began = time.monotonic()
        try:
            with patch.object(tacli, "KEYS_STALL_S", 0.3), patch.object(tacli, "KEYS_ABANDON_S", 0.5), \
                 contextlib.redirect_stderr(err), self.assertRaises(SystemExit):
                tacli._write_tokens(self.inst, "pclick:5,5")
        finally:
            stop.set()
            dll.join()
        return err.getvalue(), time.monotonic() - began

    def test_a_stalled_batch_is_abandoned_and_fails_with_the_dlls_line(self):
        err, _ = self.run_stalled()
        self.assertRegex(err, r"input: batch [0-9a-f]{12} ABANDONED: event 2/4 pclick:5,5 "
                              r"mouse=1 key=0; released 0x01")
        self.assertEqual(sorted(p.name for p in self.dir.iterdir()), ["log"])

    def test_progress_restarts_the_stall_bound(self):
        err, took = self.run_stalled(progress=8)
        self.assertIn("ABANDONED", err)
        self.assertGreater(took, 0.8 + 0.3)

    def test_a_game_that_answers_nothing_fails_after_the_abandon(self):
        err, _ = self.run_stalled(honour_abandon=False)
        self.assertIn("has not answered its abandon", err)
        self.assertIn("waiting: event 2/4", err)


class Triggers(unittest.TestCase):
    """A content trigger is renamed into place whole: a DLL that reads it whenever it is there and
    deletes it never reads it empty or in part."""

    def test_a_polling_reader_reads_every_trigger_whole(self):
        import threading
        with tempfile.TemporaryDirectory() as d:
            trig, stop, seen = Path(d) / "tagpu_peek.trigger", threading.Event(), []

            def dll():
                while not stop.is_set() or trig.exists():
                    try:
                        text = trig.read_text()
                    except FileNotFoundError:
                        continue
                    trig.unlink()
                    seen.append(text)

            reader = threading.Thread(target=dll)
            reader.start()
            for i in range(300):
                text = "".join(f"*0x511DE8+0x{i:x}:4 #{k}\n" for k in range(40))
                tacli.put_trigger(trig, text)
                while trig.exists():
                    time.sleep(0.0005)
            stop.set()
            reader.join()
            self.assertEqual(len(seen), 300)
            self.assertTrue(all(t.count("\n") == 40 for t in seen))
            self.assertEqual([p.name for p in Path(d).iterdir()], [])


class Groups(unittest.TestCase):
    """assoc is on every gadget, so only a shared one is worth showing."""

    def test_a_lone_toggle_is_not_a_group(self):
        self.assertEqual(tacli._ui_groups(snapshot([
            gadget(i=1, name="A", assoc=7, stages=2)])), {})

    def test_two_toggles_sharing_an_assoc_are(self):
        self.assertIn(7, tacli._ui_groups(snapshot([
            gadget(i=1, name="A", assoc=7, stages=2),
            gadget(i=2, name="B", assoc=7, stages=2)])))

    def test_a_scrollbar_bound_to_its_list_is(self):
        self.assertIn(5, tacli._ui_groups(snapshot([
            listbox(i=1, assoc=5),
            gadget(i=2, type="slider", id=4, name="S", assoc=5)])))

    def test_plain_buttons_sharing_an_assoc_are_not(self):
        # MAINMENU's buttons all carry an assoc and none of it means anything.
        self.assertEqual(tacli._ui_groups(snapshot([
            gadget(i=1, name="A", assoc=126),
            gadget(i=2, name="B", assoc=126)])), {})


class Items(unittest.TestCase):
    """Unknown and empty are different answers and must read differently."""

    def test_empty_text_list_says_empty(self):
        self.assertIn("(empty)", tacli._ui_render(snapshot([listbox()])))

    def test_picture_list_says_unknown(self):
        out = tacli._ui_render(snapshot([listbox(items=None, attribs=0x80)]))
        self.assertIn("items unknown", out)
        self.assertNotIn("(empty)", out)

    def test_state_column_distinguishes_them(self):
        self.assertIn("n=0", tacli._ui_state(listbox()))
        self.assertIn("n=?", tacli._ui_state(listbox(items=None)))

    def test_selected_row_is_marked(self):
        line = tacli._ui_item_line(listbox(count=3, selected=1,
                                           items=["a", "b", "c"]))
        self.assertIn("*1 b", line)
        self.assertIn("0 a", line)

    def test_long_lists_are_truncated_with_a_count(self):
        lb = listbox(count=12, items=[str(i) for i in range(12)])
        self.assertIn("+4 more", tacli._ui_item_line(lb))


class Paging(unittest.TestCase):
    """Build pages are <UNIT><n>.GUI, but not everything ending in a digit is one."""

    def test_a_build_page_reports_its_number(self):
        self.assertEqual(tacli._ui_page({"gui": "ARMCOM2.GUI"}), ("ARMCOM", 2))

    def test_the_stats_screen_is_not_a_build_page(self):
        self.assertEqual(tacli._ui_page({"gui": "ARMMAIN2.GUI"}), (None, None))

    def test_an_ordinary_screen_is_not_a_build_page(self):
        self.assertEqual(tacli._ui_page({"gui": "SKIRMISH.GUI"}), (None, None))


class QuickKeys(unittest.TestCase):
    def test_upper_case_ascii_becomes_a_lower_case_token(self):
        self.assertEqual(tacli._ui_keyname(ord("S")), "s")

    def test_quickkey_is_ascii_not_a_virtual_key(self):
        self.assertEqual(tacli._ui_keyname(ord("7")), "7")
        # 0x70 is 'p' here — ARMPATROL's accelerator — not VK_F1.
        self.assertEqual(tacli._ui_keyname(0x70), "p")

    def test_a_non_ascii_quickkey_has_no_token(self):
        # One stock gadget declares quickkey=-68, which is 0xBC as a u8.
        self.assertIsNone(tacli._ui_keyname(0xBC))

    def test_named_keys(self):
        self.assertEqual(tacli._ui_keyname(13), "return")
        self.assertEqual(tacli._ui_keyname(8), "backspace")

    def test_no_quickkey_is_none(self):
        self.assertIsNone(tacli._ui_keyname(0))


class Labels(unittest.TestCase):
    def test_hover_reports_only_text_that_appeared(self):
        before = snapshot([gadget(i=1, type="label", name="A", text="one")])
        after = snapshot([gadget(i=1, type="label", name="A", text="one"),
                          gadget(i=2, type="label", name="B", text="two")])
        self.assertEqual(tacli._ui_label_diff(before, after), ["two"])

    def test_nothing_new_is_an_empty_list(self):
        snap = snapshot([gadget(i=1, type="label", name="A", text="one")])
        self.assertEqual(tacli._ui_label_diff(snap, snap), [])


# --------------------------------------------------------------------- scenarios
#
# The scenario compiler is the one component that decides what reaches the
# engine, so it is the one worth testing exhaustively: a wrong answer here is
# 400 units in the wrong place, or a file that silently spawns nothing.


def scn(**kw):
    """A scenario document with the one required key filled in."""
    doc = {"format": tacli.SCN_FORMAT}
    doc.update(kw)
    return doc


def group(**kw):
    g = {"id": "wave", "owner": 1, "at": [1000, 1200],
         "pattern": {"kind": "grid", "cols": 20, "spacing": 24},
         "composition": [{"type": "ARMPW", "count": 200}]}
    g.update(kw)
    return g


def unit(**kw):
    u = {"type": "ARMPW", "owner": 1, "pos": [900, 1200]}
    u.update(kw)
    return u


def compile_doc(doc, catalogue=None):
    """Validate + expand, the whole pipeline a file goes through before the wire."""
    return tacli._scn_expand(tacli._scn_validate(doc, "test.json", catalogue))


CATALOGUE = {"units": ["ARMPW", "ARMROCK", "CORAK", "ARMCOM"],
             "features": ["ARMCOM_DEAD", "TREE1"],
             "maps": ["Two Continents", "Painted Desert"]}


class ScenarioSchema(unittest.TestCase):
    """Unknown keys are errors: these files are written by agents, and a typo'd
    "unit" for "units" under a permissive schema is an empty map."""

    def test_unknown_top_level_key_is_fatal(self):
        with refuses(self):
            compile_doc(scn(unit=[]))

    def test_a_foreign_format_is_refused(self):
        with refuses(self):
            compile_doc({"format": "ta-scenario/2"})

    def test_a_missing_required_key_is_fatal(self):
        with refuses(self):
            compile_doc(scn(units=[{"owner": 1, "pos": [10, 10]}]))     # no type

    def test_null_means_unset_not_a_type_error(self):
        exp = compile_doc(scn(units=[unit(facing=None, health=None)]))
        self.assertIsNone(exp["units"][0]["facing"])

    def test_a_string_where_a_number_belongs_is_fatal(self):
        with refuses(self):
            compile_doc(scn(units=[unit(health="60")]))

    def test_out_of_map_coordinates_are_fatal(self):
        with refuses(self):
            compile_doc(scn(units=[unit(pos=[900, 99999])]))

    def test_a_position_must_be_a_pair(self):
        with refuses(self):
            compile_doc(scn(units=[unit(pos=[900, 1200, 30])]))

    def test_duplicate_handles_are_fatal(self):
        with refuses(self):
            compile_doc(scn(units=[unit(id="a"), unit(id="a", pos=[10, 10])]))

    def test_an_author_handle_cannot_use_the_synthesized_marker(self):
        # '#' is reserved so a synthesized handle can never collide with a written one.
        with refuses(self):
            compile_doc(scn(units=[unit(id="wave#3")]))

    def test_facing_is_normalized_into_a_circle(self):
        self.assertEqual(compile_doc(scn(units=[unit(facing=-90)]))["units"][0]["facing"],
                         270)

    def test_out_of_range_facing_is_fatal_rather_than_wrapped(self):
        with refuses(self):
            compile_doc(scn(units=[unit(facing=9000)]))


class ScenarioOrders(unittest.TestCase):
    def test_attack_move_names_the_idiom_that_replaces_it(self):
        with self.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()) as err:
            compile_doc(scn(units=[unit(orders=[{"cmd": "attack-move", "to": [10, 10]}])]))
        self.assertIn("no such order", err.getvalue())
        self.assertIn('"attack"', err.getvalue())

    def test_unknown_orders_are_fatal(self):
        with refuses(self):
            compile_doc(scn(units=[unit(orders=[{"cmd": "harvest", "to": [10, 10]}])]))

    def test_guard_is_tas_defend(self):
        exp = compile_doc(scn(units=[unit(orders=[{"cmd": "guard", "to": [10, 10]}])]))
        self.assertEqual(exp["units"][0]["orders"][0]["cmd"], "defend")

    def test_an_order_needs_exactly_one_target(self):
        with refuses(self):
            compile_doc(scn(units=[unit(orders=[{"cmd": "attack"}])]))
        with refuses(self):
            compile_doc(scn(units=[unit(orders=[{"cmd": "attack", "to": [1, 1],
                                                 "target": "x"}])]))

    def test_stop_takes_none(self):
        self.assertEqual(len(compile_doc(scn(units=[unit(orders=[{"cmd": "stop"}])]))
                             ["units"][0]["orders"]), 1)
        with refuses(self):
            compile_doc(scn(units=[unit(orders=[{"cmd": "stop", "to": [1, 1]}])]))

    def test_a_target_may_be_declared_later_in_the_file(self):
        doc = scn(units=[unit(id="a", orders=[{"cmd": "attack", "target": "b"}]),
                         unit(id="b", pos=[10, 10])])
        self.assertEqual(compile_doc(doc)["units"][0]["orders"][0]["target"], "b")

    def test_an_undeclared_target_is_fatal(self):
        with refuses(self):
            compile_doc(scn(units=[unit(orders=[{"cmd": "attack", "target": "ghost"}])]))

    def test_a_group_is_not_a_targetable_entity(self):
        with refuses(self):
            compile_doc(scn(groups=[group()],
                            units=[unit(orders=[{"cmd": "attack", "target": "wave"}])]))

    def test_a_feature_is_targetable(self):
        # Reclaiming a wreck is the whole point of naming features.
        doc = scn(units=[unit(orders=[{"cmd": "reclaim", "target": "wreck"}])],
                  features=[{"id": "wreck", "type": "ARMCOM_DEAD", "pos": [10, 10]}])
        self.assertEqual(compile_doc(doc)["units"][0]["orders"][0]["target"], "wreck")


class ScenarioSetup(unittest.TestCase):
    def test_shootall_is_on_without_being_asked_for(self):
        self.assertTrue(compile_doc(scn())["setup"]["switches"]["shootall"])

    def test_an_explicit_false_wins(self):
        exp = compile_doc(scn(setup={"switches": {"shootall": False}}))
        self.assertFalse(exp["setup"]["switches"]["shootall"])

    def test_asking_for_resources_warns_that_apply_cannot_honour_them(self):
        # Measured live: the applier's write lands and TA recomputes storage from
        # the player's own units within about a second. `load` sets them for real,
        # through the registry, before the game exists — so the warning is about
        # the verb that cannot, and a file using it must not look like it worked.
        exp = compile_doc(scn(setup={"players": [{"slot": 0, "metal": 5000}]},
                              units=[unit(owner=0)]))
        self.assertTrue(any("metal/energy" in w for w in exp["warnings"]))

    def test_launching_does_not_warn_about_what_launching_can_do(self):
        doc = scn(setup={"players": [{"slot": 0, "metal": 5000}]},
                  units=[unit(owner=0)])
        norm = tacli._scn_validate(doc, "t", None, launching=True)
        self.assertEqual(norm["warnings"], [])

    def test_declaring_a_player_without_resources_is_quiet(self):
        exp = compile_doc(scn(setup={"players": [{"slot": 0}]}, units=[unit(owner=0)]))
        self.assertEqual(exp["warnings"], [])

    def test_an_unknown_switch_is_fatal(self):
        with refuses(self):
            compile_doc(scn(setup={"switches": {"godmode": True}}))

    def test_clear_existing_defaults_true(self):
        # A scenario contains exactly what the file says, commanders included.
        self.assertTrue(compile_doc(scn())["setup"]["clear_existing"])

    def test_commander_death_is_a_launch_key_and_never_reaches_the_wire(self):
        self.assertIsNone(compile_doc(scn())["setup"]["commander_death"])
        exp = compile_doc(scn(setup={"commander_death": True}))
        self.assertIs(exp["setup"]["commander_death"], True)
        self.assertFalse(compile_doc(scn(setup={"commander_death": False}))["setup"]
                         ["commander_death"])
        self.assertNotIn("commander", tacli._scn_wire(exp))
        for bad in (1, "on", "yes"):
            with self.subTest(bad=bad), refuses(self):
                compile_doc(scn(setup={"commander_death": bad}))

    def test_duplicate_player_slots_are_fatal(self):
        with refuses(self):
            compile_doc(scn(setup={"players": [{"slot": 1}, {"slot": 1}]}))

    def test_an_owner_must_be_a_declared_player(self):
        with refuses(self):
            compile_doc(scn(setup={"players": [{"slot": 1}]},
                            units=[unit(owner=3)]))

    def test_owners_are_range_checked_even_with_no_players_declared(self):
        with refuses(self):
            compile_doc(scn(units=[unit(owner=99)]))

    def test_slot_zero_is_a_real_player(self):
        # Measured 2026-09-01: TA's own registry keys are Player0Controller..
        # Player9Controller and the roster reports own=0 for the first of them,
        # so the slots are the engine's 0-based Players[] indices. A schema that
        # started at 1 could not name the human seat a plain launch uses.
        exp = compile_doc(scn(setup={"players": [{"slot": 0}]},
                              units=[unit(owner=0)]))
        self.assertEqual(exp["counts"]["by_owner"], {"0": 1})

    def test_slot_ten_is_not(self):
        with refuses(self):
            compile_doc(scn(setup={"players": [{"slot": 10}]}))

    def test_a_malformed_resolution_is_fatal(self):
        with refuses(self):
            compile_doc(scn(setup={"res": "1024*"}))


class ScenarioCatalogue(unittest.TestCase):
    """Layer 2: names checked against the live game, when one has been asked."""

    def test_an_unknown_unit_is_fatal(self):
        with refuses(self):
            compile_doc(scn(units=[unit(type="NOSUCH")]), CATALOGUE)

    def test_a_known_unit_passes_and_case_does_not_matter(self):
        self.assertEqual(compile_doc(scn(units=[unit(type="armpw")]),
                                     CATALOGUE)["units"][0]["type"], "ARMPW")

    def test_an_unknown_feature_is_fatal(self):
        with refuses(self):
            compile_doc(scn(features=[{"type": "NOPE", "pos": [10, 10]}]), CATALOGUE)

    def test_an_unknown_map_is_fatal(self):
        with refuses(self):
            compile_doc(scn(setup={"map": "Tw Continents"}), CATALOGUE)

    def test_without_a_catalogue_layer_two_does_not_run(self):
        self.assertEqual(compile_doc(scn(units=[unit(type="NOSUCH")]))["counts"]["units"], 1)

    def test_a_richer_catalogue_entry_still_yields_its_name(self):
        # Phase B's catalogue carries footprints too; layer 2 must not care.
        cat = {"units": [{"name": "ARMPW", "footprint": [2, 2]}]}
        self.assertEqual(compile_doc(scn(units=[unit()]), cat)["units"][0]["type"],
                         "ARMPW")


class ScenarioOnError(unittest.TestCase):
    """`on_error: "skip"` opts into best effort, and layer 2 has to honour it."""

    def test_abort_is_the_default_and_an_unknown_name_is_fatal(self):
        with refuses(self):
            compile_doc(scn(units=[unit(type="ARMNOPE")]), CATALOGUE)

    def test_skip_turns_it_into_a_warning(self):
        exp = compile_doc(scn(on_error="skip",
                              units=[unit(id="a", type="ARMPW"),
                                     unit(id="b", type="ARMNOPE", pos=[901, 1200])]),
                          CATALOGUE)
        self.assertEqual([u["type"] for u in exp["units"]], ["ARMPW", "ARMNOPE"])
        self.assertTrue(any("ARMNOPE" in w for w in exp["warnings"]))

    def test_the_unknown_name_reaches_the_wire_untouched(self):
        # Best effort is per-entity, and only the fork can do it per-entity: it
        # re-checks every name against the live game anyway. So the CLI passes the
        # name through rather than dropping the entity and reshuffling ordinals.
        exp = compile_doc(scn(on_error="skip", units=[unit(type="ARMNOPE")]), CATALOGUE)
        wire = tacli._scn_wire(exp)
        self.assertIn("onerror=skip", wire)
        self.assertIn("unit 0 ARMNOPE", wire)

    def test_skip_does_not_excuse_a_malformed_name(self):
        # Layer 1 is still absolute: "not a name" is different from "not in this game".
        with refuses(self):
            compile_doc(scn(on_error="skip", units=[unit(type="not a name!")]), CATALOGUE)


class ScenarioCanonicalNames(unittest.TestCase):
    """TA's own tables disagree about case — units are ARMPW, wrecks are
    armlab_dead — so the catalogue's spelling is the one that reaches the wire."""

    def test_the_catalogue_spelling_wins(self):
        cat = {"features": ["armlab_dead"]}
        exp = compile_doc(scn(features=[{"type": "ARMLAB_DEAD", "pos": [10, 10]}]), cat)
        self.assertEqual(exp["features"][0]["type"], "armlab_dead")

    def test_without_a_catalogue_the_author_spelling_is_kept(self):
        # Inventing a case here would be inventing a name.
        exp = compile_doc(scn(features=[{"type": "armlab_dead", "pos": [10, 10]}]))
        self.assertEqual(exp["features"][0]["type"], "armlab_dead")

    def test_a_map_name_is_canonicalized_too(self):
        exp = compile_doc(scn(setup={"map": "two continents"}), CATALOGUE)
        self.assertEqual(exp["setup"]["map"], "Two Continents")

    def test_names_come_out_of_objects_or_strings(self):
        self.assertEqual(tacli._scn_names({"units": ["ARMPW"]}, "units"),
                         {"ARMPW": "ARMPW"})
        self.assertEqual(tacli._scn_names({"units": [{"name": "armpw"}]}, "units"),
                         {"ARMPW": "armpw"})

    def test_no_list_is_not_an_empty_list(self):
        # "the catalogue does not carry maps" and "this game has no maps" are
        # different answers: only the second may fail a scenario.
        self.assertIsNone(tacli._scn_names({"units": ["ARMPW"]}, "maps"))


class ScenarioFootprints(unittest.TestCase):
    """A grid tighter than the units are wide is not the layout the file asks for."""

    CAT = {"units": [{"name": "ARMPW", "footprint": [2, 2]},
                     {"name": "ARMFLASH", "footprint": [3, 3]}]}

    def warnings(self, spacing, **pattern):
        p = {"kind": "grid", "cols": 5, "spacing": spacing}
        p.update(pattern)
        return compile_doc(scn(groups=[group(
            pattern=p, composition=[{"type": "ARMPW", "count": 10}])]),
            self.CAT)["warnings"]

    def test_a_tight_grid_warns_with_the_number_that_would_fix_it(self):
        w = self.warnings(12)
        self.assertEqual(len(w), 1)
        self.assertIn("32 world units", w[0])       # 2 cells x 16
        self.assertIn("ARMPW", w[0])

    def test_room_enough_says_nothing(self):
        self.assertEqual(self.warnings(40), [])

    def test_the_worst_unit_in_the_composition_sets_the_bar(self):
        w = compile_doc(scn(groups=[group(
            pattern={"kind": "grid", "cols": 5, "spacing": 40},
            composition=[{"type": "ARMPW", "count": 2},
                         {"type": "ARMFLASH", "count": 2}])]), self.CAT)["warnings"]
        self.assertIn("ARMFLASH", w[0])             # 3 cells x 16 = 48 > 40

    def test_a_random_scatter_has_no_spacing_to_judge(self):
        self.assertEqual(compile_doc(scn(groups=[group(
            pattern={"kind": "random", "size": [100, 100]},
            composition=[{"type": "ARMPW", "count": 10}])]), self.CAT)["warnings"], [])

    def test_a_catalogue_with_no_footprints_cannot_warn(self):
        # At the menu TA has parsed the names but not the FBIs: footprints read
        # 0x0 there, and a zero is "unknown", never "fits anywhere".
        cat = {"units": [{"name": "ARMPW", "footprint": [0, 0]}]}
        self.assertEqual(tacli._scn_footprints(cat), {})
        self.assertEqual(compile_doc(scn(groups=[group(
            pattern={"kind": "grid", "cols": 5, "spacing": 1},
            composition=[{"type": "ARMPW", "count": 10}])]), cat)["warnings"], [])


class ScenarioGrid(unittest.TestCase):
    """`at` is the centre of the formation, everywhere `at` appears."""

    def setUp(self):
        self.units = compile_doc(scn(groups=[group()]))["units"]

    def test_every_member_is_expanded(self):
        self.assertEqual(len(self.units), 200)

    def test_the_block_is_centred_on_at(self):
        xs = [u["pos"][0] for u in self.units]
        ys = [u["pos"][1] for u in self.units]
        self.assertEqual((min(xs) + max(xs)) // 2, 1000)
        self.assertEqual((min(ys) + max(ys)) // 2, 1200)

    def test_rows_are_row_major_at_the_declared_pitch(self):
        self.assertEqual(self.units[1]["pos"][0] - self.units[0]["pos"][0], 24)
        self.assertEqual(self.units[1]["pos"][1], self.units[0]["pos"][1])
        self.assertEqual(self.units[20]["pos"][1] - self.units[0]["pos"][1], 24)
        self.assertEqual(self.units[20]["pos"][0], self.units[0]["pos"][0])

    def test_a_short_group_does_not_sit_off_to_one_side(self):
        # 3 units with cols=20 is one short row, still centred on `at`.
        u = compile_doc(scn(groups=[group(
            composition=[{"type": "ARMPW", "count": 3}])]))["units"]
        self.assertEqual([p["pos"] for p in u],
                         [[976, 1200], [1000, 1200], [1024, 1200]])

    def test_composition_order_is_the_layout_order(self):
        u = compile_doc(scn(groups=[group(composition=[
            {"type": "ARMPW", "count": 2}, {"type": "ARMROCK", "count": 1}])]))["units"]
        self.assertEqual([p["type"] for p in u], ["ARMPW", "ARMPW", "ARMROCK"])

    def test_members_are_handled_by_group_and_index(self):
        self.assertEqual(self.units[7]["id"], "wave#7")
        self.assertEqual(self.units[7]["group"], "wave")

    def test_jitter_never_moves_a_unit_further_than_asked(self):
        g = group(pattern={"kind": "grid", "cols": 20, "spacing": 24, "jitter": 6})
        jittered = compile_doc(scn(groups=[g]))["units"]
        for a, b in zip(self.units, jittered):
            self.assertLessEqual(abs(a["pos"][0] - b["pos"][0]), 6)
            self.assertLessEqual(abs(a["pos"][1] - b["pos"][1]), 6)

    def test_a_group_pushed_off_the_map_is_caught_after_expansion(self):
        with refuses(self):
            compile_doc(scn(groups=[group(at=[50, 500])]))


class ScenarioPatterns(unittest.TestCase):
    def line(self, **pattern):
        p = {"kind": "line", "spacing": 10}
        p.update(pattern)
        return compile_doc(scn(groups=[group(
            pattern=p, composition=[{"type": "ARMPW", "count": 3}])]))["units"]

    def test_a_line_runs_along_x_and_is_centred(self):
        self.assertEqual([u["pos"] for u in self.line()],
                         [[990, 1200], [1000, 1200], [1010, 1200]])

    def test_the_layout_angle_turns_it(self):
        self.assertEqual([u["pos"] for u in self.line(angle=90)],
                         [[1000, 1190], [1000, 1200], [1000, 1210]])

    def test_random_stays_inside_its_rectangle(self):
        u = compile_doc(scn(groups=[group(
            pattern={"kind": "random", "size": [100, 40]},
            composition=[{"type": "ARMPW", "count": 50}])]))["units"]
        for p in u:
            self.assertTrue(950 <= p["pos"][0] <= 1050, p["pos"])
            self.assertTrue(1180 <= p["pos"][1] <= 1220, p["pos"])

    def test_each_kind_takes_only_its_own_keys(self):
        with refuses(self):      # random has no spacing
            compile_doc(scn(groups=[group(pattern={"kind": "random", "spacing": 10})]))
        with refuses(self):      # grid needs cols
            compile_doc(scn(groups=[group(pattern={"kind": "grid", "spacing": 10})]))

    def test_an_unknown_pattern_is_fatal(self):
        with refuses(self):
            compile_doc(scn(groups=[group(pattern={"kind": "spiral", "spacing": 10})]))


class ScenarioDeterminism(unittest.TestCase):
    """An expansion is a published artifact: two runs, two machines, months apart."""

    def test_the_same_document_expands_identically(self):
        doc = scn(seed=7, groups=[group(pattern={"kind": "grid", "cols": 20,
                                                 "spacing": 24, "jitter": 6})])
        a, b = compile_doc(doc), compile_doc(doc)
        self.assertEqual(json.dumps(a, sort_keys=True), json.dumps(b, sort_keys=True))

    def test_a_different_seed_lays_it_out_differently(self):
        g = group(pattern={"kind": "grid", "cols": 20, "spacing": 24, "jitter": 6})
        a = compile_doc(scn(seed=1, groups=[g]))["units"]
        b = compile_doc(scn(seed=2, groups=[g]))["units"]
        self.assertNotEqual([u["pos"] for u in a], [u["pos"] for u in b])

    def test_an_unseeded_file_is_still_deterministic(self):
        doc = scn(groups=[group()])
        self.assertEqual(compile_doc(doc)["seed"], compile_doc(doc)["seed"])

    def test_the_derived_seed_survives_reformatting(self):
        a = scn(description="x", units=[unit()])
        b = {"units": [unit()], "description": "x", "format": tacli.SCN_FORMAT}
        self.assertEqual(compile_doc(a)["seed"], compile_doc(b)["seed"])

    def test_changing_the_situation_changes_the_derived_seed(self):
        self.assertNotEqual(compile_doc(scn(units=[unit()]))["seed"],
                            compile_doc(scn(units=[unit(pos=[10, 10])]))["seed"])

    def test_the_generator_is_a_pure_function_of_its_seed(self):
        a, b = tacli._ScnRandom(99), tacli._ScnRandom(99)
        self.assertEqual([a.next() for _ in range(5)], [b.next() for _ in range(5)])

    def test_seed_zero_does_not_freeze_the_stream(self):
        r = tacli._ScnRandom(0)
        self.assertNotEqual(r.next(), r.next())


class ScenarioLimits(unittest.TestCase):
    def test_over_the_declared_unit_limit_is_fatal(self):
        with refuses(self):
            compile_doc(scn(setup={"unit_limit": 100}, groups=[group()]))

    def test_over_the_default_cap_only_warns(self):
        n = tacli.SCN_DEFAULT_LIMIT + 1
        exp = compile_doc(scn(groups=[group(composition=[{"type": "ARMPW", "count": n}])]))
        self.assertTrue(any(f"cap of {tacli.SCN_DEFAULT_LIMIT}" in w for w in exp["warnings"]))

    def test_at_the_default_cap_nothing_is_said(self):
        n = tacli.SCN_DEFAULT_LIMIT
        exp = compile_doc(scn(groups=[group(composition=[{"type": "ARMPW", "count": n}])]))
        self.assertFalse(any("per-player cap" in w for w in exp["warnings"]))

    def test_the_default_and_ceiling_are_the_dlls(self):
        # tagpu_limits.h's raised build sets the per-player ceiling AND the
        # default (the stock-limits build's 500 and 250 are behind TAGPU_LIMITS_STOCK)
        header = (Path(__file__).resolve().parents[1] / "tagpu/ddraw/inc/tagpu_limits.h").read_text()
        raised = header.split("#else", 1)[1].split("#endif", 1)[0]
        units = int(re.search(r"#define TAGPU_LIM_UNITS\s+(\d+)", raised).group(1))
        self.assertEqual((tacli.SCN_DEFAULT_LIMIT, tacli.SCN_MAX_LIMIT), (units, units))

    def test_units_are_counted_per_player_not_in_total(self):
        exp = compile_doc(scn(setup={"unit_limit": 250},
                              groups=[group(id="a", owner=1),
                                      group(id="b", owner=2, at=[2400, 1200])]))
        self.assertEqual(exp["counts"]["by_owner"], {"1": 200, "2": 200})


class ScenarioCamera(unittest.TestCase):
    def test_a_group_target_compiles_to_a_coordinate(self):
        exp = compile_doc(scn(groups=[group()], camera={"center_on": "wave"}))
        self.assertEqual(exp["camera"]["at"], [1000, 1200])

    def test_an_entity_target_stays_a_handle_for_the_fork_to_resolve(self):
        # It must centre on where the unit actually landed after the terrain snap.
        exp = compile_doc(scn(units=[unit(id="hero")], camera={"center_on": "hero"}))
        self.assertEqual(exp["camera"]["on"], ["unit", 0, "hero"])
        self.assertIsNone(exp["camera"]["at"])

    def test_a_feature_target_carries_its_own_ordinal(self):
        exp = compile_doc(scn(features=[{"id": "w", "type": "TREE1", "pos": [10, 10]}],
                              camera={"center_on": "w"}))
        self.assertEqual(exp["camera"]["on"], ["feat", 0, "w"])

    def test_exactly_one_of_at_and_center_on(self):
        with refuses(self):
            compile_doc(scn(camera={}))
        with refuses(self):
            compile_doc(scn(units=[unit(id="hero")],
                            camera={"at": [1, 1], "center_on": "hero"}))

    def test_pin_defaults_off(self):
        self.assertFalse(compile_doc(scn(camera={"at": [10, 10]}))["camera"]["pin"])


class ScenarioWire(unittest.TestCase):
    """The private line format the fork scans. Columns are positional; `-` is unset."""

    def wire(self, doc):
        return tacli._scn_wire(compile_doc(doc)).splitlines()

    def test_a_unit_line_carries_every_column_in_order(self):
        lines = self.wire(scn(units=[unit(id="hero", type="ARMCOM", facing=90,
                                          health=60, stance="hold")]))
        self.assertIn("unit 0 ARMCOM 1 900 1200 - 90 60 hold - - - -", lines)

    def test_a_cloaked_unit_carries_the_cloak_key(self):
        self.assertIn("unit 0 ARMSPY 1 900 1200 - - - - - - - - cloak=1",
                      self.wire(scn(units=[unit(type="ARMSPY", cloaked=True)])))

    def test_cloaked_false_is_the_engines_default(self):
        self.assertIn("unit 0 ARMSPY 1 900 1200 - - - - - - - -",
                      self.wire(scn(units=[unit(type="ARMSPY", cloaked=False)])))

    def test_unset_fields_are_dashes_not_guesses(self):
        self.assertIn("unit 0 ARMPW 1 900 1200 - - - - - - - -", self.wire(scn(units=[unit()])))

    def test_the_header_carries_the_seed_and_the_counts(self):
        head = self.wire(scn(seed=7, units=[unit()]))[1]
        self.assertIn("seed=7", head)
        self.assertIn("units=1", head)
        self.assertIn("onerror=abort", head)

    def test_a_map_name_keeps_its_spaces(self):
        self.assertIn("map Two Continents", self.wire(scn(setup={"map": "Two Continents"})))

    def test_switches_are_emitted_in_a_stable_order(self):
        line = [l for l in self.wire(scn(setup={"switches": {"noshake": True}}))
                if l.startswith("sw ")][0]
        self.assertEqual(line, "sw noshake=1 shootall=1")

    def test_orders_come_after_every_entity(self):
        # The fork creates the whole situation first, so an order can name a unit
        # that is spawned later in the same tick.
        lines = self.wire(scn(units=[unit(id="a", orders=[{"cmd": "attack",
                                                           "target": "b"}]),
                                     unit(id="b", pos=[10, 10])]))
        self.assertLess(max(i for i, l in enumerate(lines) if l.startswith("unit ")),
                        min(i for i, l in enumerate(lines) if l.startswith("order ")))

    def test_the_three_order_shapes(self):
        lines = self.wire(scn(
            units=[unit(id="a", orders=[{"cmd": "attack", "to": [2400, 1200]},
                                        {"cmd": "defend", "target": "b"},
                                        {"cmd": "reclaim", "target": "w"},
                                        {"cmd": "stop"}]),
                   unit(id="b", pos=[10, 10])],
            features=[{"id": "w", "type": "TREE1", "pos": [20, 20]}]))
        self.assertIn("order 0 attack pos 2400 1200", lines)
        self.assertIn("order 0 defend unit 1", lines)
        self.assertIn("order 0 reclaim feat 0", lines)
        self.assertIn("order 0 stop", lines)

    def test_ordinals_are_per_kind_and_start_at_zero(self):
        lines = self.wire(scn(units=[unit()],
                              features=[{"type": "TREE1", "pos": [20, 20]}]))
        self.assertTrue(any(l.startswith("unit 0 ") for l in lines))
        self.assertTrue(any(l.startswith("feat 0 ") for l in lines))

    def test_the_camera_line_takes_both_shapes(self):
        self.assertIn("cam pos 1700 1200 pin=1",
                      self.wire(scn(camera={"at": [1700, 1200], "pin": True})))
        self.assertIn("cam feat 0 pin=0",
                      self.wire(scn(features=[{"id": "w", "type": "TREE1",
                                               "pos": [20, 20]}],
                                    camera={"center_on": "w"})))

    def test_it_ends_with_a_marker_so_a_truncated_file_is_visible(self):
        self.assertEqual(self.wire(scn(units=[unit()]))[-1], "end")

    def test_at_and_slot_follow_the_stock_column_only_when_the_expanded_unit_has_them(self):
        # the packed calibration lane sets them on the expanded units; the schema has neither
        exp = compile_doc(scn(units=[unit(), unit(), unit(), unit()]))
        for u, keys in zip(exp["units"], ({}, {"at": 30}, {"slot": 0}, {"at": 0, "slot": 61})):
            u.update(keys)
        lines = [l for l in tacli._scn_wire(exp).splitlines() if l.startswith("unit ")]
        self.assertEqual(lines, ["unit 0 ARMPW 1 900 1200 - - - - - - - -",
                                 "unit 1 ARMPW 1 900 1200 - - - - - - - - at=30",
                                 "unit 2 ARMPW 1 900 1200 - - - - - - - - slot=0",
                                 "unit 3 ARMPW 1 900 1200 - - - - - - - - at=0 slot=61"])

    def test_the_schema_takes_no_at_or_slot(self):
        for bad in ({"at": 30}, {"slot": 2}):
            with self.subTest(bad=bad), refuses(self):
                compile_doc(scn(units=[unit(**bad)]))


class ScenarioWeaponKeys(unittest.TestCase):
    """T2's keys: a unit's fire state and slot 0's stock, and the buildweapon order with its count;
    each reaches its wire column or line, and a wrong value is refused."""

    def wire(self, doc):
        return tacli._scn_wire(compile_doc(doc)).splitlines()

    def test_fire_and_stock_are_the_last_two_columns(self):
        lines = self.wire(scn(units=[unit(fire="hold", stock=0), unit(fire="at_will", stock=200),
                                     unit(fire="return")]))
        self.assertIn("unit 0 ARMPW 1 900 1200 - - - - - - hold 0", lines)
        self.assertIn("unit 1 ARMPW 1 900 1200 - - - - - - at_will 200", lines)
        self.assertIn("unit 2 ARMPW 1 900 1200 - - - - - - return -", lines)

    def test_a_group_hands_both_to_its_members(self):
        lines = self.wire(scn(groups=[{"owner": 1, "at": [900, 1200],
                                       "pattern": {"kind": "grid", "cols": 2, "spacing": 32},
                                       "composition": [{"type": "ARMPW", "count": 2}],
                                       "fire": "hold", "stock": 3}]))
        self.assertEqual(sum(l.endswith(" hold 3") for l in lines if l.startswith("unit ")), 2)

    def test_fire_and_stock_refuse_a_wrong_value(self):
        for bad in ({"fire": "ceasefire"}, {"fire": 0}, {"stock": 201}, {"stock": -1},
                    {"stock": "5"}, {"stock": True}):
            with self.subTest(bad=bad), refuses(self):
                compile_doc(scn(units=[unit(**bad)]))

    def test_buildweapon_takes_a_count_and_after(self):
        lines = self.wire(scn(units=[unit(orders=[{"cmd": "buildweapon", "count": 2},
                                                  {"cmd": "buildweapon", "count": 200,
                                                   "after": 30}])]))
        self.assertIn("order 0 buildweapon count 2", lines)
        self.assertIn("order 0 buildweapon count 200 after=30", lines)

    def test_buildweapon_refuses_a_target_or_a_bad_count(self):
        for bad in ({"cmd": "buildweapon"}, {"cmd": "buildweapon", "count": 0},
                    {"cmd": "buildweapon", "count": 201},
                    {"cmd": "buildweapon", "count": 1, "to": [10, 10]},
                    {"cmd": "move", "to": [10, 10], "count": 1}):
            with self.subTest(bad=bad), refuses(self):
                compile_doc(scn(units=[unit(orders=[bad])]))

    def test_the_order_verb_spells_the_count(self):
        self.assertEqual(tacli._order_target("buildweapon", ["count", "5"], ""), "count 5")
        for words in ([], ["count"], ["count", "0"], ["count", "201"], ["pos", "1", "2"]):
            with self.subTest(words=words), refuses(self):
                tacli._order_target("buildweapon", words, "")
        with refuses(self):
            tacli._order_target("move", ["count", "3"], "")


class ScenarioQueue(unittest.TestCase):
    """`queue`: TA's Shift, an order joining its unit's list. Accepted with its wire line; each
    case Shift would cancel, or the applier could not order, is refused by name."""

    def wire(self, doc):
        return tacli._scn_wire(compile_doc(doc)).splitlines()

    def doc(self, orders, **extra):
        return scn(units=[unit(id="a", owner=0, orders=orders), unit(id="b", pos=[10, 10]),
                          unit(id="c", pos=[20, 20])], **extra)

    def refused(self, doc, why):
        with self.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()) as err:
            compile_doc(doc)
        self.assertIn(why, err.getvalue())

    def test_a_chain_writes_queue_last(self):
        lines = self.wire(self.doc([{"cmd": "attack", "target": "b", "after": 5},
                                    {"cmd": "attack", "target": "c", "after": 5, "queue": True}]))
        self.assertIn("order 0 attack unit 1 after=5", lines)
        self.assertIn("order 0 attack unit 2 after=5 queue", lines)
        lines = self.wire(self.doc([{"cmd": "attack", "target": "b"},
                                    {"cmd": "attack", "target": "c", "queue": True}]))
        self.assertIn("order 0 attack unit 2 queue", lines)

    def test_queue_false_is_the_plain_order(self):
        exp = compile_doc(self.doc([{"cmd": "attack", "target": "b", "queue": False}]))
        self.assertNotIn("queue", exp["units"][0]["orders"][0])
        self.assertIn("order 0 attack unit 1", tacli._scn_wire(exp).splitlines())

    def test_a_first_order_cannot_be_queued(self):
        self.refused(self.doc([{"cmd": "attack", "target": "b", "queue": True}]),
                     "the first order of a list has nothing to join")

    def test_only_a_unit_target_can_be_queued(self):
        head = {"cmd": "attack", "target": "b"}
        for bad in ({"cmd": "attack", "to": [30, 30], "queue": True},
                    {"cmd": "buildweapon", "count": 2, "queue": True},
                    {"cmd": "stop", "queue": True}):
            with self.subTest(bad=bad):
                self.refused(self.doc([head, bad]), 'only an order on a unit "target" can be queued')
        self.refused(self.doc([head, {"cmd": "reclaim", "target": "w", "queue": True}],
                              features=[{"id": "w", "type": "TREE1", "pos": [40, 40]}]),
                     "only an order on a unit can be queued")

    def test_a_repeated_target_is_refused(self):
        self.refused(self.doc([{"cmd": "attack", "target": "b"}, {"cmd": "attack", "target": "c", "queue": True},
                               {"cmd": "attack", "target": "b", "queue": True}]),
                     "'b' is already a target of this list")

    def test_a_falling_after_is_refused(self):
        self.refused(self.doc([{"cmd": "attack", "target": "b", "after": 9},
                               {"cmd": "attack", "target": "c", "after": 8, "queue": True}]),
                     "after 8 is below the previous order's 9")

    def test_queue_is_a_boolean(self):
        self.refused(self.doc([{"cmd": "attack", "target": "b"}, {"cmd": "attack", "target": "c", "queue": 1}]),
                     "expected true or false")


class ScenarioCalibrationKeys(unittest.TestCase):
    """The keys the calibration runner resets a level with: clear_features, objective, a
    seat's ai and storage, an order's after. Each is accepted with its exact wire line, and
    a wrong value is refused."""

    def wire(self, doc):
        return tacli._scn_wire(compile_doc(doc)).splitlines()

    def players(self, **kw):
        p = {"slot": 1, "controller": "ai"}
        p.update(kw)
        return [{"slot": 0, "controller": "human"}, p]

    def test_clear_features_writes_its_line_only_when_true(self):
        self.assertIn("clearfeat 1", self.wire(scn(setup={"clear_features": True})))
        self.assertFalse(any(l.startswith("clearfeat")
                             for l in self.wire(scn(setup={"clear_features": False}))))

    def test_objective_off_and_on(self):
        self.assertIn("objective off", self.wire(scn(setup={"objective": "off"})))
        self.assertIn("objective on", self.wire(scn(setup={"objective": "on"})))
        self.assertFalse(any(l.startswith("objective") for l in self.wire(scn())))

    def test_objective_refuses_another_word(self):
        with refuses(self):
            compile_doc(scn(setup={"objective": "armed"}))

    def test_a_calib_block_compiles_and_never_reaches_the_wire(self):
        lines = self.wire(scn(calib={"kind": ["winrate"], "metrics": ["winner"]}))
        self.assertFalse(any("calib" in l for l in lines[1:]))
        with refuses(self):
            compile_doc(scn(calib=["winrate"]))

    def test_ai_off_and_storage_on_the_player_line(self):
        lines = self.wire(scn(setup={"players": self.players(
            ai="off", storage={"metal": 1000000, "energy": 5000.5})}))
        self.assertIn("player 1 ai=off mstore=1000000 estore=5000.5", lines)

    def test_storage_rides_beside_the_level(self):
        lines = self.wire(scn(setup={"players": self.players(
            metal=500, storage={"metal": 5000, "energy": 5000})}))
        self.assertIn("player 1 metal=500 energy=- mstore=5000 estore=5000", lines)

    def test_storage_silences_the_launch_time_warning(self):
        plain = compile_doc(scn(setup={"players": self.players(metal=500)}))
        held = compile_doc(scn(setup={"players": self.players(
            metal=500, storage={"metal": 5000, "energy": 5000})}))
        self.assertTrue(any("launch-time" in w for w in plain["warnings"]))
        self.assertFalse(any("launch-time" in w for w in held["warnings"]))

    def test_ai_refuses_anything_but_off(self):
        with refuses(self):
            compile_doc(scn(setup={"players": self.players(ai="on")}))

    def test_storage_wants_both_and_nothing_else(self):
        for bad in ({"metal": 5}, {"metal": 5, "energy": 5, "fuel": 1},
                    {"metal": -1, "energy": 5}, {"metal": "5", "energy": 5},
                    {"metal": True, "energy": 5}, {"metal": float("inf"), "energy": 5}):
            with self.subTest(bad=bad), refuses(self):
                compile_doc(scn(setup={"players": self.players(storage=bad)}))

    def test_an_unknown_player_key_stays_fatal(self):
        with refuses(self):
            compile_doc(scn(setup={"players": self.players(aioff=True)}))

    def test_after_rides_on_every_order_shape(self):
        lines = self.wire(scn(
            units=[unit(id="a", orders=[{"cmd": "move", "to": [2400, 1200], "after": 7},
                                        {"cmd": "attack", "target": "b", "after": 1},
                                        {"cmd": "reclaim", "target": "w", "after": 255},
                                        {"cmd": "stop", "after": 3}]),
                   unit(id="b", pos=[10, 10])],
            features=[{"id": "w", "type": "TREE1", "pos": [20, 20]}]))
        self.assertIn("order 0 move pos 2400 1200 after=7", lines)
        self.assertIn("order 0 attack unit 1 after=1", lines)
        self.assertIn("order 0 reclaim feat 0 after=255", lines)
        self.assertIn("order 0 stop after=3", lines)

    def test_after_zero_is_the_plain_order(self):
        self.assertIn("order 0 move pos 2400 1200",
                      self.wire(scn(units=[unit(orders=[{"cmd": "move", "to": [2400, 1200],
                                                         "after": 0}])])))

    def test_after_outside_a_byte_is_fatal(self):
        for bad in (-1, 256, 1.5, "7"):
            with self.subTest(bad=bad), refuses(self):
                compile_doc(scn(units=[unit(orders=[{"cmd": "stop", "after": bad}])]))

    def test_the_calibration_scenarios_compile(self):
        for path in sorted((Path(__file__).resolve().parents[1] / "scenarios" / "calib")
                           .glob("*.json")):
            with self.subTest(path=path.name):
                tacli._scn_wire(tacli._scn_compile(str(path)))


class ScenarioResults(unittest.TestCase):
    """The fork answers by ordinal; the CLI puts the author's handles back."""

    def result(self, **kw):
        r = {"ok": 1, "units": {"0": {"engine_index": 7}}, "features": {}}
        r.update(kw)
        return r

    def test_ordinals_become_handles(self):
        exp = compile_doc(scn(units=[unit(id="hero")],
                              features=[{"id": "wreck", "type": "TREE1",
                                         "pos": [10, 10]}]))
        res = self.result(units={"0": {"engine_index": 7}},
                          features={"0": {"def": 3}})
        tacli._scn_rekey(res, exp)
        self.assertEqual(set(res["units"]), {"hero"})
        self.assertEqual(set(res["features"]), {"wreck"})
        self.assertEqual(res["units"]["hero"]["ordinal"], 0)

    def test_an_ordinal_with_no_entity_stays_visible(self):
        # A stale result against a re-edited scenario must not vanish silently.
        exp = compile_doc(scn(units=[unit(id="hero")]))
        res = self.result(units={"0": {}, "9": {}})
        tacli._scn_rekey(res, exp)
        self.assertEqual(set(res["units"]), {"hero", "#9"})

    def test_a_missing_section_is_left_alone(self):
        res = {"ok": 0, "errors": ["nothing was created"]}
        tacli._scn_rekey(res, compile_doc(scn()))
        self.assertEqual(res, {"ok": 0, "errors": ["nothing was created"]})


class Roster(unittest.TestCase):
    """The roster line carries UnitInGameIndex; logs without it still have to parse."""

    def parse(self, line):
        return tacli.ROSTER_RX.match(line)

    def test_it_reads_the_engine_index(self):
        m = self.parse("  u001 ARMCOM       own=0 idx=17 world=(1600,1600,91) "
                       "screen=(512,384) nano=0.00")
        self.assertEqual((m.group(2), int(m.group(4)), int(m.group(5))),
                         ("ARMCOM", 17, 1600))

    def test_a_line_written_before_idx_existed_still_parses(self):
        m = self.parse("  u001 ARMCOM       own=0 world=(1600,1600,91) "
                       "screen=(512,384) nano=0.00")
        self.assertIsNotNone(m)
        self.assertIsNone(m.group(4))


class LoadComposition(unittest.TestCase):
    """`scenario load` is composition: what it decides before anything launches."""

    def flags(self, players):
        setup = tacli._scn_setup({"setup": {"players": players}}, "t")
        return tacli._scn_player_flags(setup)

    def test_a_slot_becomes_the_launch_flag_a_human_would_type(self):
        self.assertEqual(self.flags([{"slot": 0, "controller": "human",
                                      "side": "arm", "color": 3}]), ["0:1:0:3:::5"])

    def test_core_is_side_one_and_ai_is_controller_two(self):
        self.assertEqual(self.flags([{"slot": 1, "controller": "ai",
                                      "side": "core"}]), ["1:2:1::::5"])

    def test_an_undeclared_field_is_left_alone_rather_than_guessed(self):
        # --player's fields are positional, so a colour with no side needs the
        # empty middle field: the alternative is writing a side nobody asked for.
        self.assertEqual(self.flags([{"slot": 2, "color": 4}]), ["2:2::4:::5"])

    def test_a_player_with_nothing_but_a_slot_still_names_its_controller(self):
        self.assertEqual(self.flags([{"slot": 5}]), ["5:2:::::5"])

    def test_an_ally_group_is_the_sixth_field(self):
        self.assertEqual(self.flags([{"slot": 2, "side": "arm", "ally_group": 1}]),
                         ["2:2:0::::1"])

    def test_no_ally_group_writes_the_engines_no_group(self):
        # The registry store persists across loads: leaving the key alone would
        # inherit the previous scenario's alliance, so absent is written as 5.
        self.assertTrue(self.flags([{"slot": 0, "controller": "human"}])[0].endswith(":5"))

    def setup_player(self, **fields):
        return tacli._scn_setup({"setup": {"players": [dict(slot=0, **fields)]}},
                                "t")["players"][0]

    def test_ally_groups_zero_to_four_are_accepted(self):
        for group in range(5):
            with self.subTest(group=group):
                self.assertEqual(self.setup_player(ally_group=group)["ally_group"], group)

    def test_an_absent_ally_group_parses_as_none(self):
        self.assertIsNone(self.setup_player()["ally_group"])

    def test_the_no_group_value_and_beyond_are_refused(self):
        # 5 is the engine's "no group": a scenario says it by naming no group.
        for group in (5, 9):
            with self.subTest(group=group), refuses(self):
                self.setup_player(ally_group=group)

    def test_no_players_means_no_flags(self):
        self.assertEqual(self.flags([]), [])

    def test_an_impai_seat_is_a_computer_seat_to_the_engine(self):
        # ImpAI is chosen by the store's seatai, never by the controller the registry holds
        self.assertEqual(self.flags([{"slot": 2, "controller": "impai",
                                      "side": "core"}]), ["2:2:1::::5"])

    def test_an_omitted_ally_is_no_group_never_the_stores_last(self):
        # the group an earlier scenario wrote would otherwise stay in the store, and seats that
        # all inherit one group make the Start refuse (0x479760)
        self.assertEqual(self.flags([{"slot": 0, "controller": "human"},
                                     {"slot": 1, "controller": "ai", "ally_group": 2}]),
                         ["0:1:::::5", "1:2:::::2"])

    def test_the_difficulty_is_a_word_and_absent_leaves_the_screen_alone(self):
        self.assertEqual(tacli._scn_setup({"setup": {"difficulty": "easy"}}, "t")["difficulty"],
                         "easy")
        self.assertIsNone(tacli._scn_setup({"setup": {}}, "t")["difficulty"])
        with refuses(self):
            tacli._scn_setup({"setup": {"difficulty": "brutal"}}, "t")

    def launch_values(self, players):
        class BeforeLaunch(Exception):
            pass

        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "seats.json"
            path.write_text(json.dumps({"format": "ta-scenario/1", "setup": {
                "map": "Town & Country", "players": players}}))
            args = tacli.build_parser().parse_args(["scenario", "load", "probe", str(path)])
            inst = Mock(remote=False)
            inst.running.return_value = False
            with patch.object(tacli, "Instance", return_value=inst), \
                 patch.object(tacli, "_cat_load", return_value={}), \
                 patch.object(tacli, "_launch", side_effect=BeforeLaunch) as launch:
                with self.assertRaises(BeforeLaunch):
                    tacli.cmd_scenario_load(args)
                return tacli.regstore_values(False, args=launch.call_args.args[0])

    def test_four_players_replace_the_previous_replay_count(self):
        values = self.launch_values([{"slot": 0, "controller": "human"}] +
                                   [{"slot": i, "controller": "ai"} for i in (1, 2, 3)])
        self.assertIn(("", "NumSkirmishPlayers", "REG_DWORD", 4), values)

    def test_sparse_slots_use_their_extent_instead_of_the_number_of_rows(self):
        values = self.launch_values([{"slot": 0, "controller": "human"},
                                    {"slot": 3, "controller": "ai"}])
        self.assertIn(("", "NumSkirmishPlayers", "REG_DWORD", 4), values)

    def test_no_roster_keeps_the_existing_seat_preset(self):
        self.assertFalse(any(name == "NumSkirmishPlayers" for _, name, _, _ in
                             self.launch_values([])))


class PlayerSpecs(unittest.TestCase):
    """`--player` is positional, and the compiler writes it: both ends, one test."""

    def test_the_three_keys_are_written_in_order(self):
        self.assertEqual(tacli.player_keys("0:1:0:3"),
                         [("Player0Controller", "1"), ("Player0Side", "0"),
                          ("Player0Color", "3")])

    def test_an_omitted_tail_writes_nothing_extra(self):
        self.assertEqual(tacli.player_keys("5:2"), [("Player5Controller", "2")])

    def test_an_empty_field_is_skipped_not_written_blank(self):
        # `wine reg add` with empty data would set the key to nothing at all.
        self.assertEqual(tacli.player_keys("0:1::3"),
                         [("Player0Controller", "1"), ("Player0Color", "3")])

    def test_a_spec_with_no_controller_is_refused_rather_than_ignored(self):
        with refuses(self):
            tacli.player_keys("2")

    def test_a_field_that_is_not_a_number_is_refused(self):
        # reg add fails quietly, so this would read back as a rule nobody set.
        with refuses(self):
            tacli.player_keys("0:human")

    def test_starting_resources_are_the_last_two_fields(self):
        # Measured live: TA reads these as the starting level *and* the storage,
        # which is why the same figure written into a running game does not stick.
        self.assertEqual(tacli.player_keys("0:1:0:0:5000:4000")[-2:],
                         [("Player0Metal", "5000"), ("Player0Energy", "4000")])

    def test_energy_can_be_set_without_metal(self):
        self.assertEqual(tacli.player_keys("0:1::::4000"),
                         [("Player0Controller", "1"), ("Player0Energy", "4000")])

    def test_the_ally_group_is_the_sixth_field(self):
        self.assertEqual(tacli.player_keys("2:2:0::::1")[-1], ("Player2AllyGroup", "1"))

    def test_a_seventh_field_is_refused(self):
        with refuses(self):
            tacli.player_keys("0:1:0:3:1000:1000:1:9")

    def test_every_flag_the_compiler_emits_parses(self):
        # The one seam between the two halves: setup.players compiles to these
        # strings and nothing else reads them.
        setup = tacli._scn_setup({"setup": {"players": [
            {"slot": 0, "controller": "human", "side": "arm", "color": 0,
             "metal": 5000, "energy": 5000},
            {"slot": 1, "controller": "ai", "side": "core", "ally_group": 2},
            {"slot": 2, "color": 4},
            {"slot": 3, "energy": 2000},
            {"slot": 9, "controller": "off"}]}}, "t")
        for flag in tacli._scn_player_flags(setup):
            with self.subTest(flag=flag):
                self.assertTrue(tacli.player_keys(flag))


class StartRefusal(unittest.TestCase):
    """The SKIRMISH Start's alliance test, decided from the settings block as 0x479760 decides it,
    before the click, so a refused Start dies with its reason instead of at the live wait's bound."""

    BLOCK = 0x0B8CBD10

    def refusal(self, seats):
        """`seats`: (controller, group) for each settings entry the screen counts."""
        mem = {self.BLOCK + 0x18 * i: c for i, (c, _) in enumerate(seats)}
        mem.update({self.BLOCK + 0x18 * i + 8: g for i, (_, g) in enumerate(seats)})

        def peek(inst, specs, timeout):
            vals = {tacli.SCN_SETTINGS_PEEK: self.BLOCK, tacli.SCN_SEATS_PEEK: len(seats)}
            out = []
            for spec in specs:
                v = vals[spec] if spec in vals else mem[int(spec.split(":")[0], 16)]
                out.append({"spec": spec, "value": f"{v} (0x{v:08X})"})
            return out
        with patch.object(tacli, "_peek", side_effect=peek):
            return tacli._scn_start_refusal(Mock())

    def test_two_seats_in_one_group_are_refused(self):
        self.assertIn("alliance group 1", self.refusal([(1, 1), (2, 1), (0, 1), (0, 1)]))

    def test_seats_of_two_groups_start(self):
        self.assertIsNone(self.refusal([(1, 1), (2, 2), (0, 5), (0, 5)]))

    def test_no_group_is_no_alliance(self):
        self.assertIsNone(self.refusal([(1, 5), (2, 5), (0, 5), (0, 5)]))
        self.assertIsNone(self.refusal([(1, 5), (2, 1), (0, 1), (0, 1)]))

    def test_an_off_seat_neither_refuses_nor_lets_through(self):
        self.assertIn("alliance group 2", self.refusal([(1, 2), (0, 1), (2, 2), (0, 3)]))


class LoadedMap(unittest.TestCase):
    """TA falls back silently on a map it does not have, so `load` reads it back."""

    def test_the_tnt_file_names_the_map_the_scenario_asked_for(self):
        self.assertTrue(tacli._scn_map_matches("Two Continents.tnt", "Two Continents"))

    def test_a_directory_and_a_case_difference_are_not_a_mismatch(self):
        self.assertTrue(tacli._scn_map_matches("maps\\TWO CONTINENTS.TNT",
                                               "Two Continents"))

    def test_a_different_map_is_a_mismatch(self):
        self.assertFalse(tacli._scn_map_matches("Comet Catcher.tnt", "Two Continents"))

    def test_a_name_that_merely_starts_the_same_is_a_mismatch(self):
        self.assertFalse(tacli._scn_map_matches("Two Continents 2.tnt",
                                                "Two Continents"))


class PeekValues(unittest.TestCase):
    """The peek log line is the only channel; parse it, do not re-derive it."""

    def test_a_dword_reads_as_its_decimal_half(self):
        self.assertEqual(tacli._peek_uint({"value": "6947272 (0x0069FBC8)"}), 6947272)

    def test_a_string_reads_as_its_quoted_text(self):
        self.assertEqual(tacli._peek_str({"value": '"maps\\Two Continents.tnt"'}),
                         "maps\\Two Continents.tnt")

    def test_an_unreadable_address_is_not_a_number(self):
        self.assertIsNone(tacli._peek_uint({"value": "<unreadable>"}))
        self.assertIsNone(tacli._peek_str({"value": "<unreadable pointer>"}))

    def test_a_missing_row_is_not_a_crash(self):
        self.assertIsNone(tacli._peek_uint(None))
        self.assertIsNone(tacli._peek_str(None))

    def test_a_stale_line_for_another_spec_is_not_the_answer(self):
        log = ("peek: *0x511DE8+0x38A47:4 @0x0B1ECA71 = 906 (0x0000038A)\n"
               "units: alive=1419 onscreen=0 eye=(-1,1) me=10\n"
               "peek: *0x511DE8+0x38A51:2 @0x0B1ECA7B = 1 (0x0001)\n")
        rows = tacli._peek_rows(log, ["*0x511DE8+0x38A51:2"])
        self.assertEqual([r["spec"] for r in rows], ["*0x511DE8+0x38A51:2"])
        self.assertEqual(tacli._peek_uint(rows[0]), 1)
        self.assertEqual(tacli._peek_rows(log.splitlines()[0], ["*0x511DE8+0x38A51:2"]), [])

    def test_a_spec_asked_twice_is_answered_twice(self):
        log = ("peek: 0xa @0x0000000A = 18 (0x12)\npeek: 0xb @0x0000000B = 19 (0x13)\n"
               "peek: 0xb @0x0000000B = 19 (0x13)\n")
        self.assertEqual([r["spec"] for r in tacli._peek_rows(log, ["0xa", "0xb", "0xb"])],
                         ["0xa", "0xb", "0xb"])
        self.assertEqual(len(tacli._peek_rows(log.rsplit("peek", 1)[0], ["0xa", "0xb", "0xb"])), 2)

    def test_rows_come_in_the_order_asked(self):
        log = "peek: 0x2 @0x00000002 = 2 (0x02)\npeek: 0x1 @0x00000001 = 1 (0x01)\n"
        with patch.object(tacli, "_log_cursor") as cur, \
                patch.object(tacli, "put_trigger"):
            cur.return_value.text.return_value = log
            inst = Mock(running=Mock(return_value=True), gamedir=Path("/nonexistent"))
            rows = tacli._peek(inst, ["0x1", "0x2"], 1)
        self.assertEqual([r["spec"] for r in rows], ["0x1", "0x2"])


class LogReadersPoll(unittest.TestCase):
    """talog's readers at a look every 20 ms: Cursor's one-open read returns what the listing's pass
    returns, and Tail what a whole read returns, through growth, truncation and rotation."""

    HEAD = b"log: run R%d part %d of tagpu.log, started now\n"

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.g = Path(self.tmp.name)
        (self.g / "log").mkdir()
        self.cur = self.g / "log" / "tagpu.log"
        self.cur.write_bytes(self.HEAD % (1, 1))

    def tearDown(self):
        self.tmp.cleanup()

    def append(self, data, path=None):
        with open(path or self.cur, "ab") as f:
            f.write(data)

    def rotate(self, run=1, part=2):
        self.cur.rename(self.g / "log" / "tagpu.1.log")
        self.cur.write_bytes(self.HEAD % (run, part))

    def same_as_the_listing(self, c):
        """The one-open read, when it answers, is the listing's pass to the byte."""
        quick = c._same_file()
        if quick is not None:
            self.assertEqual(quick, tacli.talog._stable(self.g, "tagpu", c._pass))
        return quick

    def test_the_cursor_reads_one_file_while_it_grows_and_the_listing_after_a_rotation(self):
        c = tacli.talog.Cursor(self.g)
        self.append(b"a\n")
        self.assertIsNotNone(self.same_as_the_listing(c))
        self.assertEqual(c.read(advance=True), b"a\n")
        self.assertEqual(c.read(advance=True), b"")
        self.append(b"b\n")
        self.rotate()
        self.append(b"c\n")
        self.assertIsNone(self.same_as_the_listing(c))   # another key: the listing reads it
        self.assertEqual(c.read(advance=True), b"b\n" + self.HEAD % (1, 2) + b"c\n")
        self.append(b"d\n")
        self.assertIsNotNone(self.same_as_the_listing(c))
        self.assertEqual(c.read(advance=True), b"d\n")

    def test_a_truncated_file_reads_as_the_listing_reads_it(self):
        c = tacli.talog.Cursor(self.g)
        self.append(b"a" * 100 + b"\n")
        c.read(advance=True)
        self.cur.write_bytes(self.HEAD % (1, 1) + b"x\n")
        self.assertEqual(self.same_as_the_listing(c), ([b""], (c.key, c.off)))

    def test_a_cursor_with_no_file_at_its_mark_takes_the_listing(self):
        self.cur.unlink()
        c = tacli.talog.Cursor(self.g)
        self.assertIsNone(c._same_file())
        self.cur.write_bytes(self.HEAD % (2, 1) + b"e\n")
        self.assertEqual(c.read(advance=True), self.HEAD % (2, 1) + b"e\n")

    def test_tail_is_the_whole_read_through_growth_truncation_and_rotation(self):
        t = tacli.talog.Tail(self.cur)
        self.assertEqual(t.read(), 0)
        self.append(b"a\n")
        at = t.read()
        self.assertEqual((at, bytes(t.data[at:])), (len(self.HEAD % (1, 1)), b"a\n"))
        for change in (lambda: self.cur.write_bytes(self.HEAD % (1, 1)),        # truncated
                       lambda: self.rotate(),                                    # rotated, shorter
                       lambda: (self.rotate(3, 1), self.append(b"z" * 500))):    # rotated, longer
            change()
            self.assertEqual(t.read(), 0)
            self.assertEqual(bytes(t.data), self.cur.read_bytes())
            self.append(b"more\n")
            self.assertEqual(bytes(t.data[t.read():]), b"more\n")
            self.assertEqual(bytes(t.data), self.cur.read_bytes())

    def test_tail_of_a_missing_file_raises_as_a_whole_read_does_and_holds_nothing(self):
        t = tacli.talog.Tail(self.cur)
        t.read()
        self.cur.unlink()
        with self.assertRaises(OSError):
            t.read()
        self.assertEqual(bytes(t.data), b"")


class AnswerWaitsNap(unittest.TestCase):
    """tacli's waits for a game's answer look every ANSWER_NAP_S on a local instance: they see the
    answer as soon as it is written, and the same answer as at their old nap."""

    def test_a_local_look_is_the_fast_one_and_a_remote_one_keeps_its_nap(self):
        with patch.object(tacli.time, "sleep") as sleep:
            tacli._answer_nap(Mock(remote=None), 0.5)
            tacli._answer_nap(Mock(remote=object()), 0.5)
        self.assertEqual([c.args[0] for c in sleep.call_args_list], [0.02, 0.5])

    def wait(self, script, pattern):
        """`tacli wait` on a real log while the game writes `script`, [(look, bytes)], each after
        that many looks; (the matched line, the looks it took)."""
        with tempfile.TemporaryDirectory() as d:
            g = Path(d)
            (g / "log").mkdir()
            cur = g / "log" / "tagpu.log"
            cur.write_bytes(b"log: run R1 part 1 of tagpu.log, started now\n")
            inst = types.SimpleNamespace(name="r1", gamedir=g, remote=None, running=lambda: True)
            looks, todo = [0], list(script)

            def sleep(_):
                looks[0] += 1
                while todo and todo[0][0] <= looks[0]:
                    with open(cur, "ab") as f:
                        f.write(todo.pop(0)[1])

            args = types.SimpleNamespace(name="r1", pattern=pattern, timeout=60, json=True)
            with patch.object(tacli, "Instance", return_value=inst), \
                    patch.object(tacli, "_answer_nap", lambda i, r: sleep(r)), \
                    contextlib.redirect_stdout(io.StringIO()) as out:
                tacli.cmd_wait(args)
            return json.loads(out.getvalue())["matched"], looks[0]

    def test_wait_takes_a_line_only_once_it_is_whole(self):
        got, looks = self.wait([(3, b"replay: playing x at GameTime 3"), (6, b"00\n")],
                               r"replay: playing .* GameTime \d+")
        self.assertEqual((got, looks), ("replay: playing x at GameTime 300", 6))

    def test_wait_on_a_crlf_log_returns_the_line_without_its_line_end(self):
        """tagpu.log's lines end in CRLF (s_eol, tagpu_log.c): the match is the line's text, and a
        pattern anchored with `$` matches it, as it did on a whole read's splitlines()."""
        got, _ = self.wait([(2, b"replay: playing x at GameTime 3\r"), (4, b"\nnext\r\n")],
                           r"GameTime \d+$")
        self.assertEqual(got, "replay: playing x at GameTime 3")

    def test_log_lines_hold_a_line_cut_between_its_cr_and_its_lf(self):
        chunks = iter(["a\r\nb\r", "\nc", "\r\n"])
        lines = tacli._LogLines(Mock(text=lambda advance: next(chunks)))
        self.assertEqual([lines(), lines(), lines()], [["a"], ["b"], ["c"]])

    def test_the_log_readers_carry_crlf_as_the_whole_reads_did(self):
        """talog.Tail and Cursor return the file's bytes, CR and all, as the whole reads they
        replaced did before decoding; tacompat's waits search them for text with no line end, or
        anchor at `^`, which a CRLF line meets as an LF one does."""
        with tempfile.TemporaryDirectory() as d:
            g = Path(d)
            (g / "log").mkdir()
            cur = g / "log" / "tagpu.log"
            cur.write_bytes(b"log: run R1 part 1 of tagpu.log, started now\r\n")
            c, t = tacli.talog.Cursor(g), tacli.talog.Tail(cur)
            t.read()
            with open(cur, "ab") as f:
                f.write(b"scenario: applied=1\r\nunits: alive=7\r\n")
            self.assertEqual(c.read(), b"scenario: applied=1\r\nunits: alive=7\r\n")
            t.read()
            self.assertEqual(bytes(t.data), cur.read_bytes())
            self.assertEqual(re.search(rb"^units: alive=(\d+)", bytes(t.data), re.M)
                             .group(1), b"7")

    def test_peek_takes_an_answer_only_once_its_line_is_whole(self):
        texts = iter(["peek: 0x1 @0x00000001 = 12",
                      "peek: 0x1 @0x00000001 = 12345 (0x00003039)\n"])
        with patch.object(tacli, "_log_cursor") as cur, patch.object(tacli, "put_trigger"), \
                patch.object(tacli.time, "sleep"):
            cur.return_value.text.side_effect = lambda: next(texts)
            inst = Mock(running=Mock(return_value=True), gamedir=Path("/nonexistent"), remote=None)
            rows = tacli._peek(inst, ["0x1"], 5)
        self.assertEqual(rows[0]["value"], "12345 (0x00003039)")


class LiveSignal(unittest.TestCase):
    """A world in memory, told from the overlay's own count."""

    def test_a_non_zero_count_is_a_live_game(self):
        m = tacli.SCN_LIVE_RX.search("units: alive=2 onscreen=1 eye=(0,7312) me=0")
        self.assertEqual(int(m.group(1)), 2)

    def test_zero_units_is_not(self):
        # Measured: this line appears at the menu, where the struct is readable
        # and the world is not there yet. Waiting on it would apply into nothing.
        self.assertIsNone(
            tacli.SCN_LIVE_RX.search("units: alive=0 onscreen=0 eye=(0,0) me=0"))


class TotalaIni(unittest.TestCase):
    """TA reads UnitLimit from its own INI, and clamps it itself to [20, 1500]."""

    def write(self, sound, limit=None):
        with tempfile.TemporaryDirectory() as d:
            inst = types.SimpleNamespace(gamedir=Path(d))
            tacli.write_totala_ini(inst, sound, limit)
            path = Path(d) / "totala.ini"
            # bytes: TA's INI is CRLF and read_text() would translate that away.
            return path.read_bytes().decode("ascii") if path.exists() else None

    def test_silence_and_a_limit_share_one_section(self):
        self.assertEqual(self.write(False, 500),
                         "[Preferences]\r\nNoDirectSound=1\r\n"
                         "UseWindowsSound=0\r\nUnitLimit=500\r\n")

    def test_a_limit_survives_sound_being_turned_on(self):
        self.assertEqual(self.write(True, 500), "[Preferences]\r\nUnitLimit=500\r\n")

    def test_nothing_to_say_leaves_no_file(self):
        self.assertIsNone(self.write(True))


class ScenarioFiles(unittest.TestCase):
    """The scenarios that ship in the repo have to stay compilable."""

    def test_a_bare_name_resolves_into_the_scenarios_directory(self):
        self.assertEqual(tacli._scn_path("200v200"), tacli.SCENARIOS / "200v200.json")

    def test_a_path_is_left_alone(self):
        self.assertEqual(tacli._scn_path("/tmp/x.json"), Path("/tmp/x.json"))
        self.assertEqual(tacli._scn_path("sub/x.json"), Path("sub/x.json"))

    def test_the_shipped_200v200_compiles_to_the_situation_it_describes(self):
        exp = tacli._scn_compile("200v200")
        self.assertEqual(exp["counts"], {"units": 401, "features": 1,
                                         "by_owner": {"0": 201, "1": 200}})
        self.assertEqual(exp["warnings"], [])
        self.assertEqual(exp["camera"]["on"], ["feat", 0, "the_wreck"])

    def test_it_expands_byte_identically_every_time(self):
        a = json.dumps(tacli._scn_compile("200v200"), sort_keys=True)
        b = json.dumps(tacli._scn_compile("200v200"), sort_keys=True)
        self.assertEqual(a, b)

    def test_every_shipped_scenario_validates(self):
        for path in sorted(tacli.SCENARIOS.glob("*.json")):
            with self.subTest(scenario=path.stem):
                tacli._scn_compile(path.stem)


class OrderVerb(unittest.TestCase):
    """The wire an `order` produces, and the refusals it makes before sending one.

    The wire is the contract with the fork: a wrong subject token or a target
    written in screen pixels would be accepted by the parser and issued against
    the wrong thing, silently. Everything here is pure string work — no game.
    """

    def subject(self, **kw):
        args = types.SimpleNamespace(sel=False, unit=None, expect=None)
        args.__dict__.update(kw)
        return tacli._order_subject(args)

    def test_sel_is_its_own_subject(self):
        self.assertEqual(self.subject(sel=True), "sel")

    def test_an_index_becomes_an_at_reference(self):
        self.assertEqual(self.subject(unit=2), "@2")

    def test_the_type_guard_rides_on_the_reference(self):
        self.assertEqual(self.subject(unit=2, expect="ARMCOM"), "@2:ARMCOM")

    def test_it_refuses_two_subjects_or_none(self):
        with refuses(self):
            self.subject(sel=True, unit=2)
        with refuses(self):
            self.subject()

    def test_it_refuses_a_guard_that_guards_nothing(self):
        with refuses(self):
            self.subject(sel=True, expect="ARMCOM")

    def test_it_refuses_a_negative_index(self):
        with refuses(self):
            self.subject(unit=-1)

    def test_order_names_and_their_aliases(self):
        self.assertEqual(tacli._order_cmd("MOVE"), "move")
        self.assertEqual(tacli._order_cmd("guard"), "defend")

    def test_attack_move_is_named_as_the_thing_ta_lacks(self):
        with refuses(self):
            tacli._order_cmd("attack-move")
        with refuses(self):
            tacli._order_cmd("fly")

    def test_targets(self):
        self.assertEqual(tacli._order_target("move", ["pos", "10", "20"], ""),
                         "pos 10 20")
        self.assertEqual(tacli._order_target("attack", ["unit", "251"], ""),
                         "unit @251")
        self.assertEqual(tacli._order_target("attack", ["unit", "251"], "CORCOM"),
                         "unit @251:CORCOM")
        self.assertEqual(tacli._order_target("stop", [], ""), "")

    def test_a_target_that_is_missing_malformed_or_surplus(self):
        for cmd, words in (("move", []), ("move", ["pos", "10"]),
                           ("move", ["pos", "x", "20"]), ("move", ["unit"]),
                           ("move", ["unit", "-1"]), ("move", ["screen", "10", "20"]),
                           ("stop", ["pos", "10", "20"])):
            with self.subTest(cmd=cmd, words=words), refuses(self):
                tacli._order_target(cmd, words, "")

    def test_a_live_feature_is_refused_with_the_way_to_say_it(self):
        with refuses(self):
            tacli._order_target("reclaim", ["feat", "87"], "")

    def test_a_type_guard_cannot_smuggle_a_second_wire_line(self):
        """The wire is line-delimited, so a newline in --expect would split it."""
        for bad in ("ARM\nCOM", "ARM COM", "ARM:COM", "", "A" * 32, "ARM\tCOM"):
            with self.subTest(bad=bad), refuses(self):
                tacli._order_type(bad, "--expect")
        self.assertEqual(tacli._order_type("ARMCOM", "--expect"), "ARMCOM")
        self.assertEqual(tacli._order_type("CORE_2b", "--expect"), "CORE_2b")

    def test_integers_are_exactly_what_the_fork_accepts(self):
        for good in ("0", "7", "-40", "1988"):
            self.assertTrue(tacli._is_int(good), good)
        for bad in ("+5", " 7 ", "1_0", "0x10", "", "7.0"):
            self.assertFalse(tacli._is_int(bad), bad)

    def test_a_guard_on_a_position_is_refused(self):
        with refuses(self):
            tacli._order_target("move", ["pos", "10", "20"], "ARMCOM")


class WindowTiling(unittest.TestCase):
    """A tile must land inside the screen — GNOME never maps a window that does
    not, so the game runs invisibly and looks like it failed to start."""

    SCREEN = (3840, 2160)

    def test_a_small_window_keeps_the_historical_grid(self):
        for slot, tile in ((0, (0, 0)), (1, (1064, 0)), (2, (2128, 0)), (3, (0, 848))):
            self.assertEqual(tacli.tile_for(slot, (1024, 768), self.SCREEN), tile)

    def test_every_slot_lands_inside_the_screen(self):
        for res in ((1024, 768), (1280, 1024), (1920, 1080)):
            for slot in range(64):
                x, y = tacli.tile_for(slot, res, self.SCREEN)
                with self.subTest(res=res, slot=slot):
                    self.assertGreaterEqual(min(x, y), 0)
                    self.assertLessEqual(x + res[0], self.SCREEN[0])
                    self.assertLessEqual(y + res[1], self.SCREEN[1])

    def test_a_window_taller_than_the_screen_is_pinned_to_the_origin(self):
        self.assertEqual(tacli.tile_for(7, (4000, 3000), self.SCREEN), (0, 0))



class SettingsStore(unittest.TestCase):
    """`ensure_store`: an instance always has a store; an explicit --res replaces
    its `resolution=`, the recorded size fills one in only where there is none,
    and a size the menu picked is kept (and read back by `store_res`)."""

    def _inst(self, tmp):
        return types.SimpleNamespace(gamedir=Path(tmp) / "gamedir")

    def test_a_missing_store_is_created_empty(self):
        with tempfile.TemporaryDirectory() as tmp:
            inst = self._inst(tmp)
            tacli.ensure_store(inst)
            self.assertEqual((inst.gamedir / "impure.cfg").read_text(), "")

    def test_res_replaces_only_the_resolution_line(self):
        with tempfile.TemporaryDirectory() as tmp:
            inst = self._inst(tmp)
            inst.gamedir.mkdir()
            (inst.gamedir / "impure.cfg").write_text("gamma=15\nresolution=native\nshadows=off\n")
            tacli.ensure_store(inst, (1024, 768))
            lines = (inst.gamedir / "impure.cfg").read_text().splitlines()
            self.assertEqual(lines, ["gamma=15", "shadows=off", "resolution=1024x768"])

    def test_the_recorded_size_fills_an_empty_store(self):
        with tempfile.TemporaryDirectory() as tmp:
            inst = self._inst(tmp)
            tacli.ensure_store(inst)                        # what create does
            tacli.ensure_store(inst, None, default_res=(800, 600))
            self.assertEqual((inst.gamedir / "impure.cfg").read_text(), "resolution=800x600\n")

    def test_a_menu_pick_survives_a_relaunch(self):
        with tempfile.TemporaryDirectory() as tmp:
            inst = self._inst(tmp)
            inst.gamedir.mkdir()
            for picked in ("resolution=3840x2160\n", "resolution=native\n"):
                (inst.gamedir / "impure.cfg").write_text("gamma=12\n" + picked)
                tacli.ensure_store(inst, None, default_res=(1024, 768))
                self.assertEqual((inst.gamedir / "impure.cfg").read_text(), "gamma=12\n" + picked)

    def test_store_res_reads_back_a_size_and_not_native(self):
        with tempfile.TemporaryDirectory() as tmp:
            inst = self._inst(tmp)
            self.assertIsNone(tacli.store_res(inst))           # no store at all
            inst.gamedir.mkdir()
            cfg = inst.gamedir / "impure.cfg"
            cfg.write_text("gamma=12\nresolution=2560x1440\n")
            self.assertEqual(tacli.store_res(inst), (2560, 1440))
            cfg.write_text("resolution=native\n")
            self.assertIsNone(tacli.store_res(inst))
            cfg.write_text("resolution=junk\n")
            self.assertIsNone(tacli.store_res(inst))

    def test_the_placement_writes_vsync_on_unless_asked(self):
        with tempfile.TemporaryDirectory() as tmp:
            inst = self._inst(tmp)
            inst.gamedir.mkdir()
            cfg = inst.gamedir / "impure.cfg"
            cfg.write_text("gamma=12\nvsync=off\nmaxfps=60\n")   # a menu's choice; a dead key
            tacli.write_placement(inst, (10, 20))
            self.assertEqual(cfg.read_text().splitlines(),
                             ["gamma=12", "display=window", "window=10,20,0,0", "vsync=on"])
            tacli.write_placement(inst, (10, 20), vsync="off")
            self.assertEqual(cfg.read_text().splitlines()[-1], "vsync=off")
            self.assertEqual(sum(ln.startswith("vsync=") for ln in cfg.read_text().splitlines()), 1)

    def test_vsync_is_a_harness_key(self):
        # a --shipped launch hands it to the player with the rest of the placement
        self.assertIn("vsync", tacli.HARNESS_KEYS)

    def test_seatai_is_written_whole_and_none_for_no_seat(self):
        # a scenario launch writes it every time, so a stale line never seats ImpAI, and `seatrush`
        # none, so a style a player's seat button left never plays in a test game
        self.assertIn("seatai", tacli.HARNESS_KEYS)
        self.assertIn("seatrush", tacli.HARNESS_KEYS)
        with tempfile.TemporaryDirectory() as tmp:
            inst = self._inst(tmp)
            inst.gamedir.mkdir()
            cfg = inst.gamedir / "impure.cfg"
            cfg.write_text("gamma=12\nseatai=3\nseatrush=1,3\n")
            tacli.write_seatai(inst, [2, 1])
            self.assertEqual(cfg.read_text().splitlines(), ["gamma=12", "seatai=1,2", "seatrush=none"])
            tacli.write_seatai(inst, [])
            self.assertEqual(cfg.read_text().splitlines(), ["gamma=12", "seatai=none", "seatrush=none"])
            tacli.write_seatai(inst, None)
            self.assertEqual(cfg.read_text().splitlines(), ["gamma=12", "seatai=none", "seatrush=none"])

    def test_every_harness_launch_writes_seatai(self):
        # a launch that names no seat replaces a stale choice with none; one that names seats
        # writes them
        with tempfile.TemporaryDirectory() as tmp:
            inst = self._inst(tmp)
            inst.gamedir.mkdir()
            cfg = inst.gamedir / "impure.cfg"
            meta = {"res": [1024, 768], "tile": (10, 20)}
            cfg.write_text("gamma=12\nseatai=2\n")
            tacli.write_harness_store(inst, meta, None, types.SimpleNamespace(res=None))
            self.assertIn("seatai=none", cfg.read_text().splitlines())
            tacli.write_harness_store(inst, meta, None, types.SimpleNamespace(res=None, seatai=None))
            self.assertIn("seatai=none", cfg.read_text().splitlines())
            tacli.write_harness_store(inst, meta, None, types.SimpleNamespace(res=None, seatai=[2]))
            lines = cfg.read_text().splitlines()
            self.assertIn("seatai=2", lines)
            self.assertEqual(sum(ln.startswith("seatai=") for ln in lines), 1)

    def test_a_takeovers_seatai_reaches_its_launch(self):
        # the takeover adds the seats its launch writes; a playing's launch writes none
        class BeforeLaunch(Exception):
            pass

        head = {"mode": 2, "settings_map": "Show Down",
                "players": [{"index": 0, "controller": 1, "side": 0, "logo": 0},
                            {"index": 1, "controller": 2, "side": 1, "logo": 1}]}
        class Unreadable(Exception):
            pass

        reader = types.SimpleNamespace(header_only=lambda path: head, Unreadable=Unreadable)
        inst = Mock(remote=False)
        inst.running.return_value = False
        for argv, want in ((["replay", "takeover", "x", "r.imprec", "--at", "391", "--player", "0",
                             "--seatai", "1"], [1]),
                           (["replay", "takeover", "x", "r.imprec", "--at", "391", "--player", "0"],
                            None),
                           (["replay", "play", "x", "r.imprec"], None)):
            with self.subTest(argv=argv):
                args = tacli.build_parser().parse_args(argv)
                with patch.object(tacli, "Instance", return_value=inst), \
                     patch.object(tacli, "_tarec", return_value=reader), \
                     patch.object(tacli, "_launch", side_effect=BeforeLaunch) as launch:
                    with self.assertRaises(BeforeLaunch):
                        args.func(args)
                self.assertEqual(launch.call_args.args[0].seatai, want)

    def test_a_running_playbacks_takeover_refuses_seatai(self):
        # the store is read at attach, so a running playback could not take it
        args = tacli.build_parser().parse_args(["replay", "takeover", "x", "--at", "391",
                                                "--player", "0", "--seatai", "1"])
        with contextlib.redirect_stderr(io.StringIO()) as err, self.assertRaises(SystemExit):
            args.func(args)
        self.assertIn("--seatai go with a recording", err.getvalue())

    def test_a_launch_inside_a_run_lock_hold_runs_under_the_gpu_cap(self):
        # the cap the run lock sized the GPU memory on, written inside a hold and gone outside one,
        # so a launch by hand after a run is not capped; a --shipped launch hands it away
        self.assertIn("gpumem", tacli.HARNESS_KEYS)
        held = json.dumps({"slots": 2, "gpu_mib": 1024, "games": 1, "tag": "s00", "resources": [],
                           "path": "/nowhere/tareplay.lock", "cap_mib": 536})
        outside = {k: v for k, v in os.environ.items() if k != tacli.runlock.ENV}
        with tempfile.TemporaryDirectory() as tmp:
            inst = self._inst(tmp)
            inst.gamedir.mkdir()
            cfg = inst.gamedir / "impure.cfg"
            meta = {"res": [1024, 768], "tile": (10, 20)}
            cfg.write_text("gamma=12\ngpumem=64\n")
            with patch.dict(os.environ, {tacli.runlock.ENV: held}):
                tacli.write_harness_store(inst, meta, None, types.SimpleNamespace(res=None))
            lines = cfg.read_text().splitlines()
            self.assertIn("gpumem=536", lines)          # the cap the hold was admitted under
            self.assertEqual(sum(ln.startswith("gpumem=") for ln in lines), 1)
            with patch.dict(os.environ, outside, clear=True):
                tacli.write_harness_store(inst, meta, None, types.SimpleNamespace(res=None))
            lines = cfg.read_text().splitlines()
            self.assertFalse(any(ln.startswith("gpumem=") for ln in lines))
            self.assertIn("gamma=12", lines)

    def test_a_shipped_launch_is_refused_inside_a_run_with_gpu_memory(self):
        # its game would take a seat of the run and carry no cap; in a run without GPU memory it
        # takes no seat, and the refusal comes before anything is made or written
        held = {"slots": 2, "gpu_mib": 1024, "games": 1, "tag": "s00", "resources": [],
                "path": "/nowhere/tareplay.lock", "cap_mib": 536}
        args = tacli.build_parser().parse_args(["launch", "nowhere-instance", "--shipped"])
        with patch.dict(os.environ, {tacli.runlock.ENV: json.dumps(held)}), \
                contextlib.redirect_stderr(io.StringIO()) as err, self.assertRaises(SystemExit):
            tacli._launch(args)
        self.assertIn("--shipped inside a run with GPU memory", err.getvalue())
        self.assertFalse(tacli.Instance("nowhere-instance", lenient=True).exists)
        no_gpu = json.dumps(dict(held, gpu_mib=0, cap_mib=None))
        with patch.dict(os.environ, {tacli.runlock.ENV: no_gpu}):
            self.assertFalse(tacli.runlock.seated())

    def test_every_harness_launch_writes_netai(self):
        # the network game's AI is ota unless the launch asks for impai, so a stale impai line
        # never plays a later launch's network seats; a --shipped launch hands it to the player
        self.assertIn("netai", tacli.HARNESS_KEYS)
        with tempfile.TemporaryDirectory() as tmp:
            inst = self._inst(tmp)
            inst.gamedir.mkdir()
            cfg = inst.gamedir / "impure.cfg"
            meta = {"res": [1024, 768], "tile": (10, 20)}
            cfg.write_text("gamma=12\nnetai=impai\n")
            tacli.write_harness_store(inst, meta, None, types.SimpleNamespace(res=None))
            self.assertIn("netai=ota", cfg.read_text().splitlines())
            tacli.write_harness_store(inst, meta, None, types.SimpleNamespace(res=None, netai="impai"))
            lines = cfg.read_text().splitlines()
            self.assertIn("netai=impai", lines)
            self.assertEqual(sum(ln.startswith("netai=") for ln in lines), 1)
            with self.assertRaises(SystemExit):
                tacli.write_netai(inst, "stock")


# ----------------------------------------------------------- remote instances

taremote = tacli.taremote


class PowerShellScript(unittest.TestCase):
    """`ps_script`, the one function that makes a remote script: one complete
    statement a line, a blank line at the end, and a DONE marker per statement."""

    TOKEN = "0123456789ab"

    def refused(self, stmt):
        with self.assertRaises(taremote.PSScriptError):
            taremote.ps_script([stmt], self.TOKEN, 1)

    def test_a_script_is_one_line_a_statement_and_ends_with_a_blank_line(self):
        s = taremote.ps_script(["Write-Output 'a'", "$x = 1; Write-Output $x"], self.TOKEN, 7)
        self.assertTrue(s.endswith("\n\n"))
        lines = s[:-2].split("\n")
        # the marker function, the sequence counter, a guarded line per statement, END
        self.assertEqual(len(lines), 5)
        for ln in lines:
            taremote.ps_check_statement(ln)
        self.assertTrue(lines[0].startswith("function __m($t) {"))
        self.assertEqual(lines[1], "$__seq = 0")
        self.assertTrue(lines[2].startswith("if ($__seq -eq 0) {"))
        self.assertIn(f"$__seq = 1; __m '@@{self.TOKEN} DONE 7 0'", lines[2])
        self.assertTrue(lines[3].startswith("if ($__seq -eq 1) {"))
        self.assertIn(f"$__seq = 2; __m '@@{self.TOKEN} DONE 7 1'", lines[3])
        self.assertEqual(lines[4], f"__m '@@{self.TOKEN} END 7'")

    def test_every_line_resets_the_error_preference_and_reports_the_inner_exception(self):
        line = taremote.ps_script(["Write-Output 'a'"], self.TOKEN, 1).split("\n")[2]
        self.assertIn("$ErrorActionPreference = 'Stop'; try {", line)
        self.assertIn("while ($__e.InnerException) { $__e = $__e.InnerException }", line)

    def test_a_statement_that_would_span_lines_is_refused(self):
        for stmt in ("Write-Output 'a'\nWrite-Output 'b'",    # two lines
                     "Write-Output 'a'\r",                     # a CR
                     "foreach ($i in 1..3) {",                 # an open block
                     "if ($x) { Write-Output (1 + 2 }",        # a bracket that never closes
                     "Write-Output 'unterminated",             # a string that runs on
                     "Get-ChildItem |",                        # a pipe that continues
                     "$a = 1,",                                # a list that continues
                     "Write-Output 1 `",                       # an explicit continuation
                     "$s = @'",                                # a here-string
                     ""):                                      # a blank line ends the script
            with self.subTest(stmt=stmt):
                self.refused(stmt)

    def test_what_tacli_never_needs_is_refused_too(self):
        for stmt in ('Write-Output "a $x"',     # double quotes expand $ and backticks
                     "Write-Output 1 # note",   # a comment (and <# spans lines)
                     "Write-Output 'é'",        # non-ASCII: the console code page
                     "Write-Output )(", "Write-Output (]"):
            with self.subTest(stmt=stmt):
                self.refused(stmt)

    def test_brackets_and_quotes_inside_a_string_do_not_count(self):
        taremote.ps_check_statement("Write-Output '{ ( [ # ` \" |'")
        taremote.ps_check_statement("Write-Output 'it''s'")

    def test_the_marker_token_is_checked(self):
        with self.assertRaises(taremote.PSScriptError):
            taremote.ps_script(["Write-Output 1"], "not hex!", 1)


class PowerShellQuoting(unittest.TestCase):
    """`ps_str`: any string becomes one-line PowerShell whose value is that string."""

    def decode(self, expr):
        if expr.startswith("'"):
            self.assertTrue(expr.endswith("'"))
            return expr[1:-1].replace("''", "'")
        b64 = re.search(r"FromBase64String\('([A-Za-z0-9+/=]*)'\)", expr).group(1)
        return base64.b64decode(b64).decode("utf-8")

    def test_every_string_round_trips_on_one_checked_line(self):
        for s in (r"C:\Program Files (x86)\Total Annihilation",
                  r"D:\Test Folder\it's here",
                  "a $var and `tick` and \"quotes\"",
                  "Zoë's map", "two\nlines", "tab\there", ""):
            with self.subTest(s=s):
                expr = taremote.ps_str(s)
                self.assertEqual(self.decode(expr), s)
                taremote.ps_check_statement(f"Write-Output {expr}")

    def test_printable_ascii_stays_a_literal_that_expands_nothing(self):
        self.assertEqual(taremote.ps_str("a $b"), "'a $b'")
        self.assertEqual(taremote.ps_str("it's"), "'it''s'")

    def test_a_newline_never_reaches_the_script(self):
        self.assertNotIn("\n", taremote.ps_str("a\nb"))


class RemoteFolders(unittest.TestCase):
    """What a remote path can name: the test folder and below, never the player's."""

    SPEC = {"ssh": "tester@example-host", "key": None,
            "player": r"C:\Games\TA Player", "folder": r"D:\tacli\r1"}

    def test_a_test_folder_overlapping_the_players_is_refused(self):
        for folder in (r"C:\Games\TA Player", r"C:\Games\TA Player\test",
                       r"C:\Games", r"c:\games\ta player\"".rstrip('"')):
            with self.subTest(folder=folder), self.assertRaises(ValueError):
                taremote.Remote(dict(self.SPEC, folder=folder))

    def test_a_relative_folder_is_refused(self):
        with self.assertRaises(ValueError):
            taremote.Remote(dict(self.SPEC, folder=r"tacli\r1"))

    def test_the_ssh_login_is_checked(self):
        for ssh in ("example-host", "a b@host", "user@host;rm"):
            with self.subTest(ssh=ssh), self.assertRaises(ValueError):
                taremote.Remote(dict(self.SPEC, ssh=ssh))

    def test_a_remote_path_stays_under_the_test_folder(self):
        root = taremote.Remote(self.SPEC).root
        self.assertEqual((root / "log/tagpu.log").win, r"D:\tacli\r1\log\tagpu.log")
        for bad in ("..", "C:", r"a\b", "x*", ""):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                root / bad

    def test_a_remote_path_is_not_a_local_path(self):
        p = taremote.Remote(self.SPEC).root / "ddraw.dll"
        with self.assertRaises(TypeError):
            open(p)


# A PowerShell string as ps_str writes it: a single-quoted literal, or the base64 form.
PS_EXPR = (r"(?:\(\[Text\.Encoding\]::UTF8\.GetString\(\[Convert\]::FromBase64String\("
           r"'[A-Za-z0-9+/=]*'\)\)\)|'(?:[^']|'')*')")
_PS_EXPR_RX = re.compile(r"\(\[Text\.Encoding\]::UTF8\.GetString\(\[Convert\]::"
                         r"FromBase64String\('([A-Za-z0-9+/=]*)'\)\)\)|'((?:[^']|'')*)'")


def ps_value(expr: str) -> str:
    """The value of one ps_str expression."""
    m = _PS_EXPR_RX.fullmatch(expr.strip())
    assert m, expr
    if m.group(1) is not None:
        return base64.b64decode(m.group(1)).decode("utf-8")
    return m.group(2).replace("''", "'")


def b64(s) -> str:
    return base64.b64encode(s if isinstance(s, (bytes, bytearray)) else s.encode("utf-8")).decode()


def sha(data) -> str:
    return hashlib.sha256(bytes(data)).hexdigest().upper()


class FakePSError(Exception):
    """A statement failing on the fake machine, as PowerShell would see it. `wrapped`:
    a .NET method's exception, which PowerShell hands the catch block wrapped in a
    MethodInvocationException; a `throw` is not wrapped."""

    def __init__(self, kind, msg, wrapped=True):
        super().__init__(msg)
        self.kind, self.msg, self.wrapped = kind, msg, wrapped


class FakePS:
    """PowerShell running a script `ps_script` made, line by line: the `__m` function,
    the `$__seq` guard, and each statement's try/catch -- whose ERR line names the
    exception the catch clause reaches (the innermost only when the clause walks
    InnerException). A line in `skip` is one PowerShell never ran."""

    GUARDED = re.compile(r"^if \(\$__seq -eq (\d+)\) \{ \$ErrorActionPreference = 'Stop'; "
                         r"try \{ (.*); \$__seq = (\d+); __m '(@@[0-9a-f]+) DONE (\d+) (\d+)' \} "
                         r"catch \{ (.*) \} \}$")

    def __init__(self, script, answer, stdout, skip=()):
        self.lines = script.split("\n")
        self.answer, self.stdout = answer, stdout
        self.skip = set(skip)
        self.seq = None
        self.vars = {}

    def run(self):
        for n, line in enumerate(self.lines):
            if n in self.skip or not line.strip():
                continue
            if line == "function __m($t) { Write-Output $t }":
                continue
            if line == "$__seq = 0":
                self.seq = 0
            elif line.startswith("__m '") and line.endswith("'"):
                self.stdout(line[5:-1])
            else:
                m = self.GUARDED.match(line)
                if not m:
                    raise AssertionError(f"not a line ps_script makes: {line[:120]}")
                i, stmt, nxt, tag, b = int(m[1]), m[2], int(m[3]), m[4], m[5]
                assert nxt == i + 1 and int(m[6]) == i, line[:120]
                if self.seq != i:
                    continue
                try:
                    out = self.answer(stmt, self.vars)
                except FakePSError as e:
                    walks = "while ($__e.InnerException) { $__e = $__e.InnerException }" in m[7]
                    inner = walks or not e.wrapped
                    kind = e.kind if inner else "MethodInvocationException"
                    msg = e.msg if inner else f"Exception calling a method: {e.msg}"
                    self.seq = -1
                    self.stdout(f"{tag} ERR {b} {i} {kind} {b64(msg)}")
                else:
                    for o in out:
                        self.stdout(o)
                    self.seq = nxt
                    self.stdout(f"{tag} DONE {b} {i}")


TEST_DLL = b"MZ our build " + b" ".join(taremote.TEST_MODE_MARKS) + b" and the rest"
R_CLOSED = ("registry: test mode -- " + taremote.TEST_MODE_R_CLOSED
            + " (jump table 0x49F494, cases 9 and 22 -> 0x49F461)")
R_REFUSED = ("registry: TEST MODE, but the -r switch's jump table at 0x49F494 is not the one "
             "this DLL knows, so the switch could write the real registry: the game is not run")


class FakeWindows(taremote.Session):
    """A remote machine in memory, behind the REAL Session: every batch is made by
    `ps_script`, run by FakePS line by line, and its marker lines are parsed by
    `Session._send` as the SSH ones are. The machine holds files, processes,
    scheduled tasks that start TotalA.exe, and TA's real registry key -- which tacli
    may read (`remote add`'s seed) and which nothing may write: `registry_writes`
    records any statement that would."""

    def __init__(self, folder, player):
        super().__init__("tester@example-host")
        self.folder, self.player = folder, player
        self.files, self.mtime, self.dirs = {}, {}, set()
        self.clock = 638000000000000000
        self.sent = []                          # every statement tacli sent, in order
        self.procs = []                         # (pid, path)
        self.next_pid = 4242
        self.key = {("", "SkirmishMap"): (1, b"the player's map\0"),
                    ("", "Interface Type"): (4, (0).to_bytes(4, "little")),
                    ("Skirmish", "Player1"): (4, (1).to_bytes(4, "little"))}
        self.registry_writes = []
        self.replaced = []                      # files put in place by [IO.File]::Replace
        self.tasks, self.action, self.settings = {}, None, None
        self.task_folders = set()               # the Task Scheduler's folders, lower-case
        self.skip_lines = set()
        self.reparse = set()                    # folders that are junctions
        self.robocopy_fails = False
        self.task_error = None                  # the task starts no game: this LastTaskResult
        self.game_exits = False                 # the game exits at once, code 1, its log
                                                # written (a refused run's is its refusal)
        # the DLL's registry line after the run's header; None: it logs none
        self.dll_says = ("registry: TEST MODE, entered by the -xtacli-test token and the "
                         "tacli-state folder beside TotalA.exe -- its registry is "
                         "tacli-state\\registry.txt: 3 keys, 79 values loaded; hooks: TotalA.exe "
                         "9 of 9 registry imports, win32.dll 2 of 2")
        # the -r closure's line, which a served run logs next (tagpu_patches.c); None: none
        self.dll_then = R_CLOSED
        self.vanish_after_listing = None        # a log file deleted right after a listing
        self.vanish_during_listing = None       # a log file renamed while a listing opens it
        self.extra_listing = []                 # rows a listing adds, as the remote sends them

    # -- the transport the real Session drives
    def _open(self):
        self.proc = types.SimpleNamespace()

    def _write(self, script):
        FakePS(script, self.answer, self.q.put, self.skip_lines).run()

    def close(self):
        self.proc = None

    def kill(self):
        self.proc = None

    # -- files
    def put(self, path, data: bytes):
        self.clock += 10_000_000
        self.files[path.lower()] = bytearray(data)
        self.mtime[path.lower()] = self.clock

    def get(self, path):
        return self.files.get(path.lower())

    def has_dir(self, p):
        p = p.lower().rstrip("\\")
        return p in self.dirs or any(k.startswith(p + "\\") for k in self.files)

    def under(self, d, exclude_ours=False):
        d = d.lower().rstrip("\\") + "\\"
        keys = [k for k in self.files if k.startswith(d)]
        if exclude_ours:
            keys = [k for k in keys if k != d + "tacli-test-folder.txt"
                    and not k.startswith(d + "tacli-state\\")]
        return keys

    def read_or_fail(self, p):
        data = self.get(p)
        if data is None:
            if not self.has_dir(ntpath.dirname(p)):
                raise FakePSError("DirectoryNotFoundException", f"Could not find a part of the path '{p}'.")
            raise FakePSError("FileNotFoundException", f"Could not find file '{p}'.")
        return data

    def store(self, folder=None) -> "taremote.RegStore":
        return taremote.RegStore.parse(bytes(self.get((folder or self.folder)
                                                      + r"\tacli-state\registry.txt")))

    # -- the statements taremote sends
    def answer(self, st, v):
        self.sent.append(st)
        E = PS_EXPR

        def after(prefix, nth=0):
            found = re.findall(re.escape(prefix) + "(" + E + ")", st)
            assert len(found) > nth, (prefix, st[:160])
            return ps_value(found[nth])

        def thrown():
            return ps_value(re.search(r"throw (" + E + ")", st).group(1))

        if st in taremote.SESSION_INIT:
            return []
        if re.search(r"reg(\.exe)? (add|delete|import)|New-ItemProperty|Set-ItemProperty|"
                     r"Remove-ItemProperty|CreateSubKey|SetValue|DeleteValue|HKCU:", st):
            self.registry_writes.append(st)
        # -- processes and the machine
        if st.startswith("Get-Process TotalA -ErrorAction SilentlyContinue | ForEach-Object"):
            return [f"{pid}|{b64(path)}" for pid, path in self.procs]
        if "Win32_ComputerSystem).UserName" in st or "WindowsIdentity]::GetCurrent().Name" in st:
            return [b64(r"HOST\tester")]
        if "$env:USERPROFILE" in st:
            return [b64(r"D:\Profiles\tester")]
        if st.startswith("Stop-Process -Id "):
            pid = int(re.search(r"-Id (\d+)", st).group(1))
            self.procs = [p for p in self.procs if p[0] != pid]
            for t in self.tasks.values():
                if t.get("pid") == pid:
                    t.update(state="Ready", result=1)
            return []
        if st.startswith("Write-Output ('' + (Get-Process -Id"):
            pid = int(re.search(r"-Id (\d+)", st).group(1))
            task = next(t for t in self.tasks.values() if t.get("pid") == pid)
            return ["Normal" if "-Priority 4" in task["settings"] else "BelowNormal"]
        # -- the registry: read only
        if "[Microsoft.Win32.Registry]::CurrentUser.OpenSubKey(" in st:
            assert "$false" in st and "SetValue" not in st
            rows, root = [], "HKEY_CURRENT_USER\\Software\\Cavedog Entertainment"
            if self.key:
                rows.append("K|" + b64(root))
                subs = sorted({sub for sub, _ in self.key})
                for sub in subs:
                    path = root + "\\Total Annihilation" + ("\\" + sub if sub else "")
                    rows.append("K|" + b64(path))
                    for (s2, name), (kind, data) in self.key.items():
                        if s2 == sub:
                            rows.append(f"V|{b64(path)}|{b64(name)}|{kind}|{b64(data)}")
            return rows
        # -- scheduled tasks
        if st.startswith("$a = New-ScheduledTaskAction"):
            self.action = {"execute": after("-Execute "), "dir": after("-WorkingDirectory "),
                           "args": after("-Argument ") if "-Argument " in st else ""}
            return []
        if st.startswith("$pr = New-ScheduledTaskPrincipal"):
            return []
        if st.startswith("$st = New-ScheduledTaskSettingsSet"):
            self.settings = st
            return []
        if st.startswith("Register-ScheduledTask"):
            self.tasks[after("-TaskName ")] = {"state": "Ready", "action": self.action,
                                              "settings": self.settings, "result": 0x41303,
                                              "path": after("-TaskPath ")}
            self.task_folders.add(after("-TaskPath ").strip("\\").lower())
            return []
        if st.startswith("Start-ScheduledTask"):
            task = self.tasks[after("-TaskName ")]
            if self.task_error is not None:
                task.update(state="Ready", result=self.task_error)
                return []
            exe = task["action"]["execute"]
            pid, self.next_pid = self.next_pid, self.next_pid + 1
            task.update(state="Running", result=taremote.TASK_RUNNING, pid=pid)
            self.put(ntpath.dirname(exe) + r"\log\tagpu.log",
                     f"log: run R{pid} part 1 of tagpu.log, started\n".encode()
                     + b"".join(ln.encode() + b"\n" for ln in (self.dll_says, self.dll_then)
                                if ln is not None))
            if self.game_exits:
                task.update(state="Ready", result=1)
                return []
            self.procs.append((pid, exe))
            return []
        if st.startswith("$t = Get-ScheduledTask") and "Unregister-ScheduledTask" in st:
            self.tasks.pop(after("-TaskName "), None)
            return []
        if st.startswith("$__s = New-Object -ComObject Schedule.Service"):
            folder = after("$_.Name -eq ").lower()
            if folder not in self.task_folders:
                return ["absent"]
            if any(t["path"].strip("\\").lower() == folder for t in self.tasks.values()):
                return ["kept"]
            self.task_folders.discard(folder)
            return ["removed"]
        if st.startswith("$t = Get-ScheduledTask") and "Get-ScheduledTaskInfo" in st:
            task = self.tasks.get(after("-TaskName "))
            return [] if task is None else [f"{task['state']}|{task['result']}"]
        # -- the DLL
        if "GetEncoding(28591).GetString([IO.File]::ReadAllBytes(" in st:
            data = self.get(after("[IO.File]::Exists("))
            marks = [ps_value(m) for m in re.findall(r"\$__t\.Contains\((" + E + r")\)", st)]
            return [str(data is not None and bool(marks)
                        and all(m.encode("latin-1") in bytes(data) for m in marks))]
        # -- the folders (`remote add`, `rm`)
        if st.startswith("$__p = [IO.Path]::GetFullPath("):
            p = ntpath.normpath(after("GetFullPath("))
            for r in self.reparse:
                if (p.lower() + "\\").startswith(r.lower() + "\\"):
                    raise FakePSError("RuntimeException", f"{r} is a junction or a link", wrapped=False)
            v["real"] = p
            return []
        if st.startswith("$__a = $__real;") or st.startswith("$__b = $__real;"):
            v[st[3]] = v["real"]
            return [b64(v["real"])]
        if st.startswith("$__da = $__a.Substring(0, 2)"):
            return []
        if st.startswith("if ($__real -ne "):
            if v["real"].lower() != after("if ($__real -ne ").lower():
                raise FakePSError("RuntimeException", "the test folder now resolves elsewhere",
                                  wrapped=False)
            return []
        if "the player''s folder has no TotalA.exe" in st:
            if self.get(after("[IO.File]::Exists(")) is None:
                raise FakePSError("RuntimeException", "the player's folder has no TotalA.exe",
                                  wrapped=False)
            return []
        if "is itself a tacli test folder" in st:
            return []
        if st.startswith("if (Test-Path -LiteralPath") and "the test folder already exists" in st:
            p = after("Test-Path -LiteralPath ")
            if self.has_dir(p) or self.get(p) is not None:
                raise FakePSError("RuntimeException", "the test folder already exists", wrapped=False)
            return []
        if st.startswith("$m = Get-ChildItem -LiteralPath") and "Measure-Object" in st:
            keys = self.under(after("-LiteralPath "), exclude_ours="Where-Object" in st)
            return [f"{len(keys)} {sum(len(self.files[k]) for k in keys)}"]
        if st.startswith("$d = (Get-Item"):
            return ["999999999999"]
        if st.startswith("[IO.File]::WriteAllText("):
            m = re.fullmatch(r"\[IO\.File\]::WriteAllText\((" + E + "), (" + E + r")\)", st)
            self.put(ps_value(m.group(1)), ps_value(m.group(2)).encode())
            return []
        if "& robocopy.exe" in st:
            if self.robocopy_fails:
                raise FakePSError("RuntimeException", "robocopy exited 8", wrapped=False)
            m = re.search(r"& robocopy\.exe (" + E + ") (" + E + ") /E", st)
            src, dst = ps_value(m.group(1)), ps_value(m.group(2))
            for k in self.under(src):
                self.put(dst + "\\" + k[len(src) + 1:], bytes(self.files[k]))
            return []
        if "[IO.File]::WriteAllLines(" in st and "Get-FileHash" in st:
            dst = after("$n = (")
            lines = [sha(self.files[k]) + " " + k[len(dst) + 1:] for k in self.under(dst, True)]
            self.put(after("WriteAllLines("), "\r\n".join(lines).encode())
            return []
        if " copied') } else { [IO.File]::WriteAllBytes(" in st:
            f = after("[IO.File]::Exists(")
            if self.get(f) is not None:
                self.put(f + ".tacli-original", bytes(self.get(f)))
                return [ntpath.basename(f) + " copied"]
            self.put(f + ".tacli-absent", b"")
            return [ntpath.basename(f) + " absent"]
        if "no tacli marker in the test folder" in st:
            if self.get(after("[IO.File]::Exists(")) is None:
                raise FakePSError("RuntimeException", thrown(), wrapped=False)
            return []
        if st.startswith("$t = [IO.File]::ReadAllText("):
            text = bytes(self.get(after("ReadAllText("))).decode()
            if not text.startswith(after("$t.StartsWith(")):
                raise FakePSError("RuntimeException", "the marker names another instance",
                                  wrapped=False)
            return []
        if st.startswith("$__st = New-Object Collections.Stack"):
            folder = after("$__st.Push(").lower()
            for r in self.reparse:
                if r.lower().startswith(folder + "\\"):
                    raise FakePSError("RuntimeException", f"{r} is a junction or link inside the "
                                      f"test folder", wrapped=False)
            return []
        if st.startswith("[IO.Directory]::Delete("):
            folder = after("[IO.Directory]::Delete(").lower()
            for k in self.under(folder):
                self.files.pop(k)
            self.dirs = {d for d in self.dirs if not (d + "\\").startswith(folder + "\\")}
            return []
        # -- files
        if st.startswith("Write-Output ([IO.File]::Exists("):
            p = after("[IO.File]::Exists(")
            return [str(self.get(p) is not None or ("Directory" in st and self.has_dir(p)))]
        if st.startswith("$i = New-Object IO.FileInfo"):
            data = self.get(after("IO.FileInfo "))
            if data is None:
                return ["absent"]
            return [f"{len(data)} {self.mtime[after('IO.FileInfo ').lower()]}"]
        if "$n = [Math]::Min(256, $f.Length); $h = New-Object" in st:
            data = self.read_or_fail(after("[IO.File]::Open("))
            pos, want = map(int, re.search(r"Seek\((\d+), 'Begin'\); \$b = New-Object byte\[\] (\d+)",
                                           st).groups())
            return [b64(bytes(data[:256])), b64(bytes(data[pos:pos + want]))]
        if st.startswith("$f = [IO.File]::Open(") and "[void]$f.Seek(" in st:
            data = self.read_or_fail(after("[IO.File]::Open("))
            pos, want = map(int, re.search(r"Seek\((\d+), 'Begin'\); \$b = New-Object byte\[\] (\d+)",
                                           st).groups())
            return [b64(bytes(data[pos:pos + want]))]
        if "no record of the original beside it" in st:
            p, b = after("[IO.File]::Exists("), after("[IO.File]::Exists(", 1)
            if (self.get(p) is not None and self.get(b) is None
                    and self.get(after("[IO.File]::Exists(", 2)) is None):
                raise FakePSError("RuntimeException", "refusing to replace " + p, wrapped=False)
            return []
        if "$__row = @([IO.File]::ReadAllLines(" in st:
            p, b = after("[IO.File]::Exists("), after("[IO.File]::Exists(", 1)
            listed, rel = after("ReadAllLines("), after("$_.Substring(65) -eq ")
            player = ps_value(re.search(r"elseif \(\[IO\.File\]::Exists\((" + E + ")", st).group(1))
            if self.get(p) is not None and self.get(b) is None and self.get(listed) is not None:
                rows = [ln for ln in bytes(self.get(listed)).decode().splitlines()
                        if len(ln) > 65 and ln[65:].lower() == rel.lower()]
                if rows:
                    want = rows[0][:64]
                    if sha(self.get(p)) == want:
                        src = p
                    elif self.get(player) is not None and sha(self.get(player)) == want:
                        src = player
                    else:
                        raise FakePSError("RuntimeException", f"refusing to replace {p}: neither "
                                          f"it nor the player's copy is still the original",
                                          wrapped=False)
                    self.put(b, bytes(self.get(src)))
            return []
        if st.startswith("[IO.File]::WriteAllBytes("):
            m = re.fullmatch(r"\[IO\.File\]::WriteAllBytes\((" + E + r"), \[Convert\]::"
                             r"FromBase64String\('([A-Za-z0-9+/=]*)'\)\)", st)
            self.put(ps_value(m.group(1)), base64.b64decode(m.group(2)))
            return []
        if st.startswith("$s = [IO.File]::Open(") and "'Append'" in st:
            self.files[after("[IO.File]::Open(").lower()] += base64.b64decode(
                re.search(r"FromBase64String\('([A-Za-z0-9+/=]*)'\)", st).group(1))
            return []
        if st.startswith("Move-Item -LiteralPath"):
            data = self.files.pop(after("-LiteralPath ").lower())
            self.put(after("-Destination "), bytes(data))
            return []
        if "[IO.File]::Replace(" in st:
            dst, tmp = after("[IO.File]::Exists("), after("[IO.File]::Replace(")
            old = dst + ".tacli-old"
            if self.get(dst) is None and self.get(old) is not None:
                self.put(dst, bytes(self.files.pop(old.lower())))   # a half-failed replace
            else:
                self.files.pop(old.lower(), None)
            if self.get(dst) is not None:
                self.replaced.append(dst)       # the name was never free
            self.put(dst, bytes(self.files.pop(tmp.lower())))
            return []
        if "'busy'" in st:
            p, tmp = after("[IO.File]::Exists("), after("[IO.File]::Delete(")
            if self.get(p) is not None:
                self.files.pop(tmp.lower(), None)
                return ["busy"]
            self.put(p, bytes(self.files.pop(tmp.lower())))
            return ["placed"]
        if "'gone'" in st:
            if self.files.pop(after("[IO.File]::Exists(").lower(), None) is None:
                return ["absent"]
            return ["gone"]
        if st.startswith("[void][IO.Directory]::CreateDirectory("):
            self.dirs.add(after("CreateDirectory(").lower().rstrip("\\"))
            return []
        if "-Filter *.log -File" in st:
            logdir = after("[IO.Directory]::Exists(").lower() + "\\"
            if self.vanish_during_listing:
                gone, self.vanish_during_listing = self.vanish_during_listing, None
                self.files.pop(gone.lower(), None)
                raise FakePSError("FileNotFoundException", f"Could not find file '{gone}'.")
            rows = [f"{b64(k[len(logdir):])}|{len(v_)}|{b64(bytes(v_[:256]))}"
                    for k, v_ in self.files.items()
                    if k.startswith(logdir) and k.endswith(".log") and "\\" not in k[len(logdir):]]
            if self.vanish_after_listing:
                self.files.pop(self.vanish_after_listing.lower(), None)
                self.vanish_after_listing = None
            return rows + self.extra_listing
        if "Get-ChildItem -LiteralPath" in st and "-Filter" in st:
            d = after("-LiteralPath ").lower() + "\\"
            pat = re.compile(fnmatch.translate(after("-Filter ").lower()))
            return [b64(k[len(d):]) for k in self.files
                    if k.startswith(d) and "\\" not in k[len(d):] and pat.match(k[len(d):])]
        if "Get-FileHash" in st and "MD5" in st:
            return [hashlib.md5(bytes(self.get(after("-LiteralPath ")))).hexdigest().upper()]
        raise AssertionError(f"FakeWindows has no answer for: {st[:160]}")


class FakeClock:
    """time.time and time.sleep for a test: sleeping moves the clock and is recorded."""

    def __init__(self):
        self.t = 1_000_000.0
        self.slept = []

    def time(self):
        return self.t

    def sleep(self, s):
        self.slept.append(round(s, 3))
        self.t += max(s, 0.0)


class FakeCapturePass(FakeWindows):
    """The fake machine plus the gui pass's A/B latch, kept the way the DLL keeps it:
    a capture latches, and the latch clears only once the pass's own poll has seen
    the lever gone -- modelled as the lever having been gone for POLL seconds."""

    POLL = 1.0

    def __init__(self, folder, player, now):
        super().__init__(folder, player)
        self.now = now
        self.latched = False
        self.gone_at = None
        self.captures = 0

    def answer(self, st, v):
        lever = (self.folder + r"\tagpu_gui.ab").lower()
        before = lever in self.files
        out = super().answer(st, v)
        after = lever in self.files
        if before and not after:
            self.gone_at = self.now()
        elif after and not before:
            if self.latched and (self.gone_at is None or self.now() - self.gone_at < self.POLL):
                return out                  # no poll has seen it gone: still latched
            self.latched = True
            self.captures += 1
            self.put(self.folder + r"\tagpu_gui_vk.ppm", b"P6\n4 2\n255\n" + bytes(24))
            self.files[(self.folder + r"\log\tagpu.log").lower()] += \
                b"vk: shot: wrote tagpu_gui_vk.ppm, 4x2\n"
        return out


class RemoteRouting(unittest.TestCase):
    """A remote instance answers the G21c verbs through the remote machine, and every
    other verb refuses before touching anything."""

    FOLDER = r"D:\Test Folder\r1"
    PLAYER = r"C:\Games\TA Player"

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.saved = (tacli.INSTANCES, taremote.SESSION_FACTORY)
        self.addCleanup(self.restore)
        tacli.INSTANCES = Path(self.tmp.name)
        taremote._SESSIONS.clear()
        self.win = FakeWindows(self.FOLDER, self.PLAYER)
        taremote.SESSION_FACTORY = lambda ssh, key: self.win
        self.write_meta("r1", self.FOLDER)
        self.fill_test_folder(self.FOLDER)
        self.before = dict(self.win.key)

    def fill_test_folder(self, folder):
        """What `remote add` leaves: the copied files, their hash list, the protected
        records. The player's folder holds the same files."""
        copied = {"ddraw.dll": b"x", "impure.cfg": b"x",
                  "tagpu_vk.gpus": b"1 the player's GPU\n",      # the DLL rewrites it at start
                  "ErrorLog.txt": b"the player's crash\n", "TotalA.exe": b"MZ"}
        for name, data in copied.items():
            self.win.put(f"{folder}\\{name}", data)
            self.win.put(f"{self.PLAYER}\\{name}", data)
        for name in ("impure.cfg", "ddraw.dll"):
            self.win.put(f"{folder}\\{name}.tacli-original", b"x")
        self.win.put(f"{folder}\\totala.ini.tacli-absent", b"")
        self.win.put(f"{folder}\\tacli-test-folder.txt",
                     f"instance={ntpath.basename(folder)}\nplayer={self.PLAYER}\n".encode())
        self.win.put(f"{folder}\\tacli-state\\copied.txt", "\r\n".join(
            f"{sha(data)} {name}" for name, data in copied.items()).encode())
        # the registry store `remote add` seeds, and the DLL a launch deployed earlier
        seed = taremote.RegStore()
        seed.set_sz(taremote.STORE_TA, "SkirmishMap", "the player's map")
        seed.set_dword(taremote.STORE_TA + r"\Skirmish", "Player1", 1)
        self.win.put(f"{folder}\\tacli-state\\registry.txt", seed.format())
        self.win.put(f"{folder}\\ddraw.dll", TEST_DLL)

    def restore(self):
        tacli.INSTANCES, taremote.SESSION_FACTORY = self.saved
        taremote._SESSIONS.clear()

    def write_meta(self, name, folder, **extra):
        d = Path(self.tmp.name) / name
        d.mkdir(exist_ok=True)
        meta = {"name": name, "type": "remote",
                "remote": {"ssh": "tester@example-host", "key": None,
                           "player": self.PLAYER, "folder": folder,
                           "task": f"\\tacli\\{name}", "console_user": r"HOST\tester"},
                "gamedir": folder, "shield": True, "defaults": False}
        meta.update(extra)
        (d / "instance.json").write_text(json.dumps(meta))

    def meta_now(self, name="r1"):
        return json.loads((Path(self.tmp.name) / name / "instance.json").read_text())

    def main(self, *argv):
        with contextlib.redirect_stdout(io.StringIO()) as so, \
                contextlib.redirect_stderr(io.StringIO()) as se:
            try:
                tacli.main(list(argv))
                code = 0
            except SystemExit as e:
                code = e.code
        return code, so.getvalue(), se.getvalue()

    def local_files(self, name="r1"):
        return sorted(p.name for p in (Path(self.tmp.name) / name).rglob("*"))

    # -- routing
    def test_every_other_verb_refuses_and_sends_nothing(self):
        for argv in (["create", "r1"], ["click", "r1", "1", "2"], ["wheel", "r1", "1"],
                     ["order", "r1", "stop", "--sel"], ["gui", "r1", "on"],
                     ["peek", "r1", "*0x511DE8"], ["weapons", "r1"], ["shot", "r1"],
                     ["roster", "r1"], ["wait", "r1", "x"], ["units", "r1"],
                     ["features", "r1"], ["maps", "r1"], ["switches", "r1"],
                     ["catalogue", "r1"], ["scenario", "apply", "r1", "x"]):
            with self.subTest(argv=argv):
                code, _, err = self.main(*argv)
                self.assertEqual(code, 1)
                self.assertIn("does not reach a remote instance", err)
                self.assertEqual(self.win.sent, [])

    def test_a_positional_named_like_a_verb_does_not_reroute(self):
        # `order`'s positional order is `cmd`, which once read as the `stop` verb
        self.win.procs = [(4242, self.FOLDER + r"\TotalA.exe")]
        code, _, err = self.main("order", "r1", "stop", "--sel")
        self.assertEqual(code, 1)
        self.assertIn("`order` does not reach", err)
        self.assertEqual(self.win.procs, [(4242, self.FOLDER + r"\TotalA.exe")])

    def test_the_minimum_verbs_route_to_their_remote_forms(self):
        parser = tacli.build_parser()
        for argv, func in ((["launch", "r1"], tacli.cmd_remote_launch),
                           (["stop", "r1"], tacli.cmd_remote_stop),
                           (["rm", "r1"], tacli.cmd_remote_rm),
                           (["arm", "r1", "gui.on"], tacli.cmd_arm),
                           (["keys", "r1", "tab"], tacli.cmd_keys),
                           (["ui", "r1"], tacli.cmd_ui),
                           (["eye", "r1", "1", "2"], tacli.cmd_eye),
                           (["scenario", "load", "r1", "x"], tacli.cmd_scenario_load),
                           (["log", "r1"], tacli.cmd_log),
                           (["ab", "r1", "gui"], tacli.cmd_ab),
                           (["crash", "r1"], tacli.cmd_crash),
                           (["shield", "r1", "off"], tacli.cmd_shield)):
            with self.subTest(argv=argv):
                args = parser.parse_args(argv)
                tacli._route_remote(args)
                self.assertIs(args.func, func)

    def test_a_local_instance_is_not_rerouted(self):
        d = Path(self.tmp.name) / "l1"
        d.mkdir()
        (d / "instance.json").write_text(json.dumps({"name": "l1"}))
        args = tacli.build_parser().parse_args(["launch", "l1"])
        tacli._route_remote(args)
        self.assertIs(args.func, tacli.cmd_launch)

    def test_unusable_remote_metadata_is_skipped_by_the_loops_over_every_instance(self):
        d = Path(self.tmp.name) / "broken"
        d.mkdir()
        (d / "instance.json").write_text(json.dumps({"name": "broken", "type": "remote",
                                                     "remote": {"ssh": "no host"}}))
        code, out, err = self.main("ls")
        self.assertEqual(code, 0)
        self.assertIn("r1", out)
        self.assertIn("broken: its remote metadata is unusable", err)
        self.assertEqual(self.main("eye", "broken", "1", "2")[0], 1)

    def test_metadata_that_does_not_read_is_refused_by_every_verb(self):
        # read as {} it would look local, and `rm` would delete the directory
        d = Path(self.tmp.name) / "torn"
        d.mkdir()
        (d / "instance.json").write_text('{"name": "torn", "type": "rem')
        for argv in (["rm", "torn"], ["launch", "torn"], ["stop", "torn"],
                     ["eye", "torn", "1", "2"], ["arm", "torn", "gui.on"]):
            with self.subTest(argv=argv):
                code, _, err = self.main(*argv)
                self.assertEqual(code, 1)
                self.assertIn("does not read", err)
        self.assertTrue((d / "instance.json").exists())
        code, out, err = self.main("ls")
        self.assertEqual(code, 0)
        self.assertIn("r1", out)
        self.assertIn("torn: its metadata", err)
        self.assertEqual(self.win.sent, [])

    def test_metadata_is_replaced_whole(self):
        inst = tacli.Instance("r1")
        before = inst.meta_path.read_text()
        with self.assertRaises(TypeError):
            inst.save_meta({"name": "r1", "bad": object()})     # fails while writing
        self.assertEqual(inst.meta_path.read_text(), before)
        self.assertEqual(sorted(p.name for p in inst.dir.iterdir()), ["instance.json"])
        inst.save_meta(dict(json.loads(before), shield=False))
        self.assertFalse(self.meta_now()["shield"])
        self.assertEqual(sorted(p.name for p in inst.dir.iterdir()), ["instance.json"])

    def test_metadata_saved_by_two_commands_at_once_stays_whole(self):
        # a temporary name shared by both writers let one truncate what the other was
        # moving; each writer's own name leaves one whole file or the other
        import threading
        inst = tacli.Instance("r1")
        bad = []

        def saver(tag):
            for i in range(60):
                try:
                    inst.save_meta({"name": "r1", "tag": tag, "i": i, "pad": tag * 20000})
                    json.loads(inst.meta_path.read_text())
                except (OSError, ValueError) as e:
                    bad.append(e)

        threads = [threading.Thread(target=saver, args=(t,)) for t in "abcd"]
        for t in threads:
            t.start()
        for t in threads:
            t.join()
        self.assertEqual(bad, [])
        self.assertIn(json.loads(inst.meta_path.read_text())["tag"], "abcd")
        self.assertEqual(sorted(p.name for p in inst.dir.iterdir()), ["instance.json"])

    # -- the file channels
    def test_arm_and_disarm_write_the_lever_in_the_test_folder(self):
        self.assertEqual(self.main("arm", "r1", "native.on=all wrecks")[0], 0)
        self.assertEqual(bytes(self.win.get(self.FOLDER + r"\tagpu_native.on")), b"all wrecks\n")
        self.assertEqual(self.main("arm", "r1", "native.on=off")[0], 0)
        self.assertIsNone(self.win.get(self.FOLDER + r"\tagpu_native.on"))
        self.assertEqual(self.local_files(), ["instance.json"])

    def test_eye_and_shield(self):
        self.main("eye", "r1", "100", "200")
        self.assertEqual(bytes(self.win.get(self.FOLDER + r"\tagpu_eye.txt")), b"100 200\n")
        self.main("eye", "r1", "--release")
        self.assertIsNone(self.win.get(self.FOLDER + r"\tagpu_eye.txt"))
        self.win.put(self.FOLDER + r"\tagpu_shield.on", b"")
        self.main("shield", "r1", "off")
        self.assertIsNone(self.win.get(self.FOLDER + r"\tagpu_shield.on"))
        self.assertFalse(self.meta_now()["shield"])

    def game_takes_key_batches(self, answer="done: {n} events; engine {n}, menu 0, dropped 0, "
                                              "untracked 0"):
        """The game as tagpu_input.c is to tacli: each batch file taken as it lands, deleted,
        and answered in the log by its id. Returns the batches taken, as their files read."""
        log = (self.FOLDER + r"\log\tagpu.log").lower()
        keys = (self.FOLDER + r"\tagpu_keys.txt").lower()
        self.win.put(log, b"log: run R1 part 1 of tagpu.log, started\n")
        taken, real = [], self.win.answer

        def take(st, v):
            out = real(st, v)
            if keys in self.win.files:
                text = bytes(self.win.files.pop(keys)).decode()
                taken.append(text)
                bid, _, tokens = text.strip().partition(" ")
                n = 2 * len(tokens.split())
                self.win.files[log] += (f"input: batch {bid[1:]} taken: {tokens}\n"
                                        f"input: batch {bid[1:]} {answer.format(n=n)}\n").encode()
            return out
        self.win.answer = take
        return taken

    def test_keys_wait_for_their_batch_answer_and_never_append(self):
        taken = self.game_takes_key_batches()
        code, out, _ = self.main("keys", "r1", "tab", "tab", "--json")
        self.assertEqual(code, 0)
        self.assertEqual(len(taken), 1)
        self.assertRegex(taken[0], r"^#[0-9a-f]{12} tab tab\n$")
        res = json.loads(out)
        self.assertEqual((res["events"], res["engine"], res["dropped"]), (4, 4, 0))
        self.assertIsNone(self.win.get(self.FOLDER + r"\tagpu_keys.txt"))
        self.assertFalse(any("AppendAllText" in s for s in self.win.sent))

    def test_a_refused_key_batch_fails_the_command(self):
        self.game_takes_key_batches(answer="REFUSED: not a token: tab")
        code, _, err = self.main("keys", "r1", "tab", "tab")
        self.assertNotEqual(code, 0)
        self.assertIn("REFUSED: not a token", err)

    def test_crash_reads_the_test_folders_error_log(self):
        self.win.put(self.FOLDER + r"\ErrorLog.txt",
                     (f"{self.FOLDER}\\TotalA.exe\nmodule TotalA.exe at 0001:00012345\n").encode())
        code, out, _ = self.main("crash", "r1")
        self.assertEqual(code, 0)
        self.assertIn("r1 CRASHED in TotalA.exe", out)

    def test_a_non_ascii_process_path_still_matches_the_test_folder(self):
        folder = "D:\\Test Folder\\Zoë"
        self.write_meta("z1", folder)
        self.fill_test_folder(folder)
        self.win.procs = [(4242, folder + "\\TotalA.exe")]
        self.assertEqual(tacli.Instance("z1").pid(), 4242)

    # -- the log mirror
    def test_log_reads_the_current_run_through_a_local_mirror(self):
        self.win.put(self.FOLDER + r"\log\tagpu.1.log", b"log: run OLD part 1 of tagpu.log, x\nold\n")
        self.win.put(self.FOLDER + r"\log\tagpu.log", b"log: run NEW part 1 of tagpu.log, x\nhello\n")
        code, out, _ = self.main("log", "r1")
        self.assertEqual(code, 0)
        self.assertIn("hello", out)
        self.assertNotIn("old", out)
        # a second read fetches only what was appended
        self.win.files[(self.FOLDER + r"\log\tagpu.log").lower()] += b"world\n"
        self.win.sent.clear()
        code, out, _ = self.main("log", "r1")
        self.assertIn("world", out)
        reads = [s for s in self.win.sent if "Seek(" in s]
        self.assertEqual(len(reads), 1)
        self.assertIn("Seek(42, 'Begin')", reads[0])

    def test_an_unchanged_log_is_neither_fetched_nor_rewritten(self):
        self.win.put(self.FOLDER + r"\log\tagpu.log", b"log: run NEW part 1 of tagpu.log, x\nhello\n")
        self.main("log", "r1")
        mirror = Path(self.tmp.name) / "r1" / "remote-log" / "log" / "tagpu.log"
        stamp = mirror.stat().st_mtime_ns
        self.win.sent.clear()
        self.main("log", "r1")
        self.assertFalse([s for s in self.win.sent if "Seek(" in s])
        self.assertEqual(mirror.stat().st_mtime_ns, stamp)

    def test_a_log_that_vanishes_after_the_listing_restarts_the_sync(self):
        self.win.put(self.FOLDER + r"\log\tagpu.1.log", b"log: run NEW part 1 of tagpu.log, x\nold part\n")
        self.win.put(self.FOLDER + r"\log\tagpu.log", b"log: run NEW part 2 of tagpu.log, x\nhello\n")
        self.win.vanish_after_listing = self.FOLDER + r"\log\tagpu.1.log"
        code, out, err = self.main("log", "r1")
        self.assertEqual(code, 0, err)
        self.assertIn("hello", out)

    def test_a_log_rotated_inside_the_listing_restarts_the_sync(self):
        self.win.put(self.FOLDER + r"\log\tagpu.log", b"log: run NEW part 1 of tagpu.log, x\nhello\n")
        self.win.vanish_during_listing = self.FOLDER + r"\log\tagpu.1.log"
        code, out, err = self.main("log", "r1")
        self.assertEqual(code, 0, err)
        self.assertIn("hello", out)

    def test_a_listed_name_that_is_not_a_log_file_name_is_ignored(self):
        self.win.put(self.FOLDER + r"\log\tagpu.log", b"log: run NEW part 1 of tagpu.log, x\nhello\n")
        head = b64(b"log: run NEW part 1 of tagpu.log, x\n")
        self.win.extra_listing = [f"{b64('..' + chr(92) + 'escape.log')}|40|{head}",
                                  f"{b64('../escape.log')}|40|{head}"]
        code, _, err = self.main("log", "r1")
        self.assertEqual(code, 0, err)
        self.assertEqual(sorted(p.name for p in (Path(self.tmp.name) / "r1").rglob("*.log")),
                         ["tagpu.log"])

    # -- the .ab capture
    def capture_machine(self):
        """Swap in the machine with a gui pass on it, a running game and a fake clock."""
        clock = FakeClock()
        for name in ("time", "sleep"):
            self.addCleanup(setattr, tacli.time, name, getattr(tacli.time, name))
            setattr(tacli.time, name, getattr(clock, name))
        win = FakeCapturePass(self.FOLDER, self.PLAYER, clock.time)
        win.files, win.mtime = self.win.files, self.win.mtime
        win.procs = [(4242, self.FOLDER + r"\TotalA.exe")]
        win.put(self.FOLDER + r"\log\tagpu.log", b"log: run NEW part 1 of tagpu.log, x\n")
        self.win = win
        taremote.SESSION_FACTORY = lambda ssh, key: win
        taremote._SESSIONS.clear()
        return win, clock

    def test_ab_fetches_the_capture_and_leaves_no_lever(self):
        win, clock = self.capture_machine()
        code, out, err = self.main("ab", "r1", "gui")
        self.assertEqual(code, 0, err)
        self.assertIn("gui: 4x2 ->", out)
        fetched = Path(self.tmp.name) / "r1" / "ab" / "tagpu_gui_vk.ppm"
        self.assertEqual(fetched.read_bytes(), bytes(win.get(self.FOLDER + r"\tagpu_gui_vk.ppm")))
        self.assertIsNone(win.get(self.FOLDER + r"\tagpu_gui.ab"))
        self.assertEqual(clock.slept, [])       # nothing to settle on a first capture

    def test_a_second_ab_waits_for_the_pass_to_see_the_lever_gone(self):
        # The pass re-arms only once its own poll has seen the lever absent; an `ab`
        # straight after another would otherwise re-create it inside that window,
        # find the latch still set, and time out.
        win, clock = self.capture_machine()
        self.assertEqual(self.main("ab", "r1", "gui")[0], 0)
        code, _, err = self.main("ab", "r1", "gui")
        self.assertEqual(code, 0, err)
        self.assertEqual(win.captures, 2)
        self.assertEqual(clock.slept, [2.0])

    def test_ab_clears_a_leftover_lever_before_arming(self):
        win, clock = self.capture_machine()
        win.latched = True                      # an earlier arming, never removed
        win.put(self.FOLDER + r"\tagpu_gui.ab", b"")
        code, _, err = self.main("ab", "r1", "gui", "--settle", "1.5")
        self.assertEqual(code, 0, err)
        self.assertEqual(win.captures, 1)
        self.assertEqual(clock.slept, [1.5])

    # -- launch, stop, and TA's registry as a file
    def use_fake_clock(self):
        clock = FakeClock()
        for name in ("time", "sleep"):
            self.addCleanup(setattr, tacli.time, name, getattr(tacli.time, name))
            setattr(tacli.time, name, getattr(clock, name))
        return clock

    def use_built_dll(self, data):
        with tempfile.NamedTemporaryFile(delete=False, suffix=".dll") as f:
            f.write(data)
        self.addCleanup(Path(f.name).unlink)
        self.addCleanup(setattr, tacli, "BUILT_DLL", tacli.BUILT_DLL)
        tacli.BUILT_DLL = Path(f.name)

    def test_launch_refuses_beside_a_game_it_did_not_start(self):
        self.win.procs = [(77, self.PLAYER + r"\TotalA.exe")]
        code, _, err = self.main("launch", "r1", "--keep-dll")
        self.assertEqual(code, 1)
        self.assertIn("may be the player's game", err)
        self.assertFalse(any(s.startswith(("Register-ScheduledTask", "Start-ScheduledTask"))
                             for s in self.win.sent))

    def test_launch_refuses_local_only_flags(self):
        code, _, err = self.main("launch", "r1", "--window", "800x600")
        self.assertEqual(code, 1)
        self.assertIn("--window", err)
        self.assertEqual(self.win.sent, [])

    def test_launch_puts_the_test_values_into_the_store_and_never_the_registry(self):
        code, out, err = self.main("launch", "r1", "--keep-dll", "--map", "Two Continents",
                                   "--player", "2:2:1")
        self.assertEqual(code, 0, err)
        self.assertEqual(self.win.registry_writes, [])
        self.assertEqual(self.win.key, self.before)
        store = self.win.store()
        ta = taremote.STORE_TA
        self.assertEqual(store.get(ta, "SkirmishMap")[1:], (1, b"Two Continents\0"))
        self.assertEqual(store.get(ta, "Interface Type")[1:], (4, (1).to_bytes(4, "little")))
        self.assertEqual(store.get(ta, "musicvol")[1:], (4, bytes(4)))
        self.assertEqual(store.get(ta + r"\Skirmish", "Player2Controller")[1:],
                         (4, (2).to_bytes(4, "little")))
        self.assertEqual(store.get(ta + r"\Skirmish", "Player1")[1:],
                         (4, (1).to_bytes(4, "little")))           # the seed's, kept
        self.assertIn("TA's settings key there is not written", out)
        # the task runs the game itself, from the test folder, at normal priority, with
        # the token that tells the DLL this is a test launch
        task = self.win.tasks["r1"]
        self.assertEqual(task["path"], "\\tacli\\")
        self.assertEqual(task["action"]["execute"], self.FOLDER + r"\TotalA.exe")
        self.assertEqual(task["action"]["dir"], self.FOLDER)
        self.assertEqual(task["action"]["args"], taremote.TEST_TOKEN)
        self.assertIn("-Priority 4", task["settings"])
        self.assertIn("priority Normal", out)
        # the shield is on by default, as it is locally
        self.assertIsNotNone(self.win.get(self.FOLDER + r"\tagpu_shield.on"))
        self.assertIsNotNone(self.win.get(self.FOLDER + r"\tagpu_nowarp.on"))
        self.assertIsNotNone(self.win.get(self.FOLDER + r"\tagpu_defaults.off"))

    def test_a_launch_that_changes_no_value_leaves_the_store_file_alone(self):
        self.assertEqual(self.main("launch", "r1", "--keep-dll")[0], 0)
        self.main("stop", "r1")
        stamp = self.win.mtime[(self.FOLDER + r"\tacli-state\registry.txt").lower()]
        self.assertEqual(self.main("launch", "r1", "--keep-dll")[0], 0)
        self.assertEqual(self.win.mtime[(self.FOLDER + r"\tacli-state\registry.txt").lower()], stamp)

    def test_launch_refuses_a_test_folder_without_a_store(self):
        self.win.files.pop((self.FOLDER + r"\tacli-state\registry.txt").lower())
        self.use_built_dll(TEST_DLL + b" v2")
        code, _, err = self.main("launch", "r1")
        self.assertEqual(code, 1)
        self.assertIn("would not run the game", err)
        self.assertEqual(self.win.tasks, {})
        # read first: nothing was written, the DLL not deployed
        self.assertEqual(bytes(self.win.get(self.FOLDER + r"\ddraw.dll")), TEST_DLL)
        self.assertFalse(any("WriteAllBytes(" in st for st in self.win.sent))

    def test_the_launch_holds_the_instance_lock_from_the_game_check_to_the_task(self):
        # flock does not cross SSH: the lock is in the instance's metadata folder, local to
        # tacli, taken before the check that no game runs and held past the task's start
        taken = []

        def try_lock(*_):
            with open(tacli.INSTANCES / "r1" / "tacli.lock", "a") as f:
                try:
                    tacli.fcntl.flock(f, tacli.fcntl.LOCK_EX | tacli.fcntl.LOCK_NB)
                    taken.append(True)
                except BlockingIOError:
                    taken.append(False)
        for name in ("procs", "task_start"):
            real = getattr(taremote.Remote, name)
            self.addCleanup(setattr, taremote.Remote, name, real)
            setattr(taremote.Remote, name,
                    lambda rem, *a, _real=real: (try_lock(), _real(rem, *a))[1])
        code, _, err = self.main("launch", "r1", "--keep-dll")
        self.assertEqual(code, 0, err)
        self.assertGreaterEqual(len(taken), 2)      # the check, the start, the polls
        self.assertFalse(any(taken), taken)
        try_lock()                                  # and released once the DLL has the store
        self.assertEqual(taken[-1], True)

    def test_the_store_is_put_in_place_without_ever_being_missing(self):
        # Move-Item -Force deletes the target and then moves: a launch in between would
        # find no store. Replace swaps the file in; the name never goes free.
        self.assertEqual(self.main("launch", "r1", "--keep-dll", "--map", "Two Continents")[0], 0)
        self.assertIn(self.FOLDER + r"\tacli-state\registry.txt", self.win.replaced)
        self.assertFalse(any(st.startswith("Move-Item") and "registry.txt" in st
                             for st in self.win.sent))
        self.assertIsNone(self.win.get(self.FOLDER + r"\tacli-state\registry.txt.tacli-old"))
        self.assertIsNone(self.win.get(self.FOLDER + r"\tacli-state\registry.txt.tacli-tmp"))

    def test_launch_fails_when_the_dll_refuses_its_run(self):
        # the refused run wrote its header, and its dying process can still be seen
        self.win.dll_says = ("registry: TEST MODE, entered by the -xtacli-test token and the "
                             "tacli-state folder beside TotalA.exe, but "
                             "tacli-state\\registry.txt did not load whole (the line above "
                             "says why): the game is not run")
        code, out, err = self.main("launch", "r1", "--keep-dll")
        self.assertEqual(code, 1)
        self.assertIn("the DLL did not run the game: " + self.win.dll_says, err)
        self.assertNotIn("pid=", out)

    def test_launch_fails_when_the_run_logs_no_registry_line(self):
        clock = self.use_fake_clock()
        self.win.dll_says = self.win.dll_then = None
        code, _, err = self.main("launch", "r1", "--keep-dll", "--timeout", "5")
        self.assertEqual(code, 1)
        self.assertIn("logged no registry line in 5s", err)
        self.assertTrue(clock.slept)

    def test_launch_fails_when_the_run_serves_the_store_but_says_nothing_of_minus_r(self):
        self.use_fake_clock()
        self.win.dll_then = None
        code, _, err = self.main("launch", "r1", "--keep-dll", "--timeout", "5")
        self.assertEqual(code, 1)
        self.assertIn("said the store is served but not that the -r switch is closed in 5s", err)

    def test_launch_fails_when_the_minus_r_closure_refuses_after_the_store_is_served(self):
        self.win.dll_then = R_REFUSED
        code, _, err = self.main("launch", "r1", "--keep-dll")
        self.assertEqual(code, 1)
        self.assertIn("the DLL did not run the game: " + self.win.dll_says + " | " + R_REFUSED, err)

    def test_launch_fails_on_a_run_that_is_not_in_test_mode(self):
        self.win.dll_says = ("registry: real (no -xtacli-test token, and no tacli-state "
                             "folder beside TotalA.exe)")
        code, _, err = self.main("launch", "r1", "--keep-dll")
        self.assertEqual(code, 1)
        self.assertIn("did not enter test mode", err)

    def test_the_store_is_read_after_the_running_game_check(self):
        # a game still running (or exiting) owns the store: nothing reads it before then
        self.win.files.pop((self.FOLDER + r"\tacli-state\registry.txt").lower())
        self.win.procs = [(77, self.PLAYER + r"\TotalA.exe")]
        code, _, err = self.main("launch", "r1", "--keep-dll")
        self.assertEqual(code, 1)
        self.assertIn("may be the player's game", err)
        self.win.procs = [(78, self.FOLDER + r"\TotalA.exe")]
        code, out, err = self.main("launch", "r1", "--keep-dll")
        self.assertEqual(code, 0, err)
        self.assertFalse(any("registry.txt" in st for st in self.win.sent))

    def test_a_half_failed_replace_is_named_and_healed(self):
        # ReplaceFile's error 1177 leaves the target renamed to .tacli-old
        store = self.FOLDER + r"\tacli-state\registry.txt"
        self.win.put(store + ".tacli-old", bytes(self.win.files.pop(store.lower())))
        code, _, err = self.main("launch", "r1", "--keep-dll")
        self.assertEqual(code, 1)
        self.assertIn("registry.txt.tacli-old", err)
        self.assertEqual(self.win.tasks, {})
        # the next write through _write_stmts puts the old file back first
        root = taremote.Remote(self.meta_now()["remote"])
        (root.root / "tacli-state" / "registry.txt").write_bytes(b"new\r\n")
        self.assertEqual(bytes(self.win.get(store)), b"new\r\n")
        self.assertIn(store, self.win.replaced)
        self.assertIsNone(self.win.get(store + ".tacli-old"))

    def test_launch_refuses_the_r_and_d_switches_by_their_second_character(self):
        # the engine dispatches on the character after the dash, whatever follows it
        for a in ("-r", "/R", "-register", "-r12", "/Reg", "-d", "-df", "/Display",
                  "-dprinton", "-DebugHelper", "-disableimagehlplines"):
            with self.subTest(a=a):
                for argv in (["launch", "r1", "--keep-dll", "--arg=" + a],
                             ["launch", "nosuch", "--arg=" + a]):
                    code, _, err = self.main(*argv)
                    self.assertEqual(code, 1)
                    self.assertIn(f"refusing {a!r}", err)
        self.assertEqual(self.win.tasks, {})
        for argv in (["launch", "r1", "--keep-dll", "--arg=" + taremote.TEST_TOKEN],
                     ["launch", "nosuch", "--arg=" + taremote.TEST_TOKEN]):
            code, _, err = self.main(*argv)
            self.assertEqual(code, 1)
            self.assertIn("marks a tacli test launch", err)

    def test_launch_refuses_a_store_that_does_not_parse(self):
        self.win.put(self.FOLDER + r"\tacli-state\registry.txt", b"HKLM\\Software\\x\r\n")
        code, _, err = self.main("launch", "r1", "--keep-dll")
        self.assertEqual(code, 1)
        self.assertIn("does not parse", err)
        self.assertEqual(bytes(self.win.get(self.FOLDER + r"\tacli-state\registry.txt")),
                         b"HKLM\\Software\\x\r\n")
        self.assertEqual(self.win.tasks, {})

    def test_launch_refuses_a_dll_without_the_store(self):
        # --keep-dll on the player's copy: a shipped DLL would serve the real registry
        self.win.put(self.FOLDER + r"\ddraw.dll", b"MZ a shipped build")
        code, _, err = self.main("launch", "r1", "--keep-dll")
        self.assertEqual(code, 1)
        self.assertIn("is not one that fails closed", err)
        self.assertEqual(self.win.tasks, {})
        # a build of a tree without it is refused before it is uploaded; so is a build with
        # the store but not the fail-closed test mode and the -r closure
        for old in (b"MZ an older build", b"MZ registry: TEST MODE -- an earlier store"):
            with self.subTest(old=old):
                self.use_built_dll(old)
                code, _, err = self.main("launch", "r1")
                self.assertEqual(code, 1)
                self.assertIn("is not a DLL that fails closed", err)
                self.assertEqual(bytes(self.win.get(self.FOLDER + r"\ddraw.dll")),
                                 b"MZ a shipped build")

    def test_launch_deploys_a_dll_with_the_store(self):
        self.use_built_dll(TEST_DLL + b" v2")
        code, out, err = self.main("launch", "r1")
        self.assertEqual(code, 0, err)
        self.assertEqual(bytes(self.win.get(self.FOLDER + r"\ddraw.dll")), TEST_DLL + b" v2")
        self.assertIn("deployed", out)

    def test_a_task_that_starts_no_game_reports_its_result(self):
        self.use_fake_clock()
        self.win.task_error = 0x80070002
        code, _, err = self.main("launch", "r1", "--keep-dll")
        self.assertEqual(code, 1)
        self.assertIn("no TotalA.exe from the test folder is running", err)
        self.assertIn("last result 0x80070002", err)

    def test_a_game_gone_before_it_was_seen_is_reported_by_its_exit_code(self):
        self.use_fake_clock()
        self.win.game_exits = True
        code, _, err = self.main("launch", "r1", "--keep-dll")
        self.assertEqual(code, 1)
        self.assertIn("no TotalA.exe from the test folder is running", err)
        self.assertIn("is Ready, last result 0x00000001", err)

    def test_a_game_the_dll_ended_at_attach_is_reported_by_its_refusal(self):
        # gone before tacli saw a process: the task's exit code, and the log says why
        self.use_fake_clock()
        self.win.game_exits = True
        self.win.dll_says = ("registry: TEST MODE, entered by the -xtacli-test token and the "
                             "tacli-state folder beside TotalA.exe, but there is no memory for "
                             "the store: the game is not run")
        self.win.dll_then = None
        code, _, err = self.main("launch", "r1", "--keep-dll")
        self.assertEqual(code, 1)
        self.assertIn("the DLL did not run the game: " + self.win.dll_says, err)
        self.assertNotIn("last result", err)

    def test_stop_ends_the_game_and_writes_no_registry(self):
        self.main("launch", "r1", "--keep-dll", "--map", "Two Continents")
        code, out, err = self.main("stop", "r1")
        self.assertEqual(code, 0, err)
        self.assertIn("stopped r1 (pid 4242)", out)
        self.assertEqual(self.win.procs, [])
        self.assertEqual(self.win.registry_writes, [])
        self.assertEqual(self.win.key, self.before)

    def test_launch_waits_through_a_test_folder_with_no_log_yet(self):
        # a folder from before the log sink: reading log\tagpu.log fails inside a .NET
        # method, which PowerShell wraps; the missing file must still read as "none yet"
        self.assertFalse(self.win.has_dir(self.FOLDER + r"\log"))
        code, out, err = self.main("launch", "r1", "--keep-dll")
        self.assertEqual(code, 0, err)
        self.assertIn("pid=4242", out)

    def test_rm_keeps_the_task_folder_while_another_task_is_in_it(self):
        other = r"D:\Test Folder\r2"
        self.write_meta("r2", other)
        self.fill_test_folder(other)
        self.assertEqual(self.main("launch", "r1", "--keep-dll")[0], 0)
        self.main("stop", "r1")
        self.assertEqual(self.main("launch", "r2", "--keep-dll")[0], 0)
        code, out, err = self.main("rm", "r1")
        self.assertEqual(code, 0, err)
        self.assertEqual(self.win.task_folders, {"tacli"})
        self.assertIn("kept: it holds another task", out)
        code, out, err = self.main("rm", "r2", "--force")
        self.assertEqual(code, 0, err)
        self.assertEqual(self.win.task_folders, set())

    # -- the store's format: the DLL's (tagpu_regstore.h), byte for byte
    STORE_TEXT = (b"# a comment\r\n"
                  b"HKCU\\Software\\Cavedog Entertainment\r\n"
                  b"HKCU\\Software\\Cavedog Entertainment\\Total Annihilation\r\n"
                  b"HKCU\\Software\\Cavedog Entertainment\\Total Annihilation\tGamma\tdword\t12\r\n"
                  b"HKCU\\Software\\Cavedog Entertainment\\Total Annihilation\t\tsz\t\r\n"
                  b"HKCU\\Software\\Cavedog Entertainment\\Total Annihilation\tSkirmishMap\tsz\t"
                  b"100%25 Caf%E9%09x\r\n"
                  b"HKCU\\Software\\Cavedog Entertainment\\Total Annihilation\tblob\thex(3)\t00ff10\r\n"
                  b"HKCU\\Software\\Cavedog Entertainment\\Total Annihilation\tnone\thex(0)\t\n"
                  b"HKCU\\Software\\Cavedog Entertainment\\Total Annihilation\\Skirmish\tP%251\t"
                  b"hex(1)\t410042\r\n")

    def test_the_store_reads_every_type_and_escape(self):
        s = taremote.RegStore.parse(self.STORE_TEXT)
        ta = taremote.STORE_TA
        self.assertEqual(s.get(ta, "gamma"), (b"Gamma", 4, (12).to_bytes(4, "little")))
        self.assertEqual(s.get(ta, ""), (b"", 1, b"\0"))
        self.assertEqual(s.get(ta, "SkirmishMap")[2], b"100% Caf\xe9\tx\0")
        self.assertEqual(s.get(ta, "blob")[1:], (3, b"\x00\xff\x10"))
        self.assertEqual(s.get(ta, "none")[1:], (0, b""))
        self.assertEqual(s.get(ta + r"\Skirmish", "P%1")[1:], (1, b"A\0B"))   # an sz with a NUL
        self.assertEqual(len(s.keys()), 3)

    def test_the_store_writes_what_it_reads(self):
        s = taremote.RegStore.parse(self.STORE_TEXT)
        again = taremote.RegStore.parse(s.format())
        self.assertEqual(again.format(), s.format())
        self.assertTrue(s.format().startswith(b"# tacli registry store"))
        self.assertIn(b"\tSkirmishMap\tsz\t100%25 Caf%E9%09x\r\n", s.format())
        self.assertIn(b"\\Skirmish\tP%251\thex(1)\t410042\r\n", s.format())

    def test_the_store_refuses_what_the_dll_refuses(self):
        for bad in (b"HKLM\\Software\\x",                              # outside the root
                    b"HKCU\\Software\\Cavedog Entertainment\\\\x",     # an empty component
                    b"HKCU\\Software\\Cavedog Entertainment\\x\\",
                    b"HKCU\\Software\\Cavedog Entertainment\tn\tdword\t4294967296",
                    b"HKCU\\Software\\Cavedog Entertainment\tn\tdword\t-1",
                    b"HKCU\\Software\\Cavedog Entertainment\tn\tsz\ta%00b",
                    b"HKCU\\Software\\Cavedog Entertainment\tn\tsz\t50%",
                    b"HKCU\\Software\\Cavedog Entertainment\tn\thex(1)\t0",
                    b"HKCU\\Software\\Cavedog Entertainment\tn\tqword\t1",
                    b"HKCU\\Software\\Cavedog Entertainment\tn\tsz",
                    b"HKCU\\Software\\Cavedog Entertainment\tn\tsz\t\xe9"):
            with self.subTest(bad=bad):
                with self.assertRaises(ValueError):
                    taremote.RegStore.parse(bad + b"\r\n")

    def test_the_store_holds_to_the_dlls_limits(self):
        # the DLL's buffers (tagpu_regstore.c): measured on its rs_unesc, a key path of 511
        # bytes, a name of 1023 and an sz of 65535 load, one byte more does not
        root = taremote.STORE_ROOT.encode("ascii")
        key = lambda n: root + b"\\" + b"k" * (n - len(root) - 1)
        line = lambda k, rest=b"": k + rest + b"\r\n"
        ok = {"key": line(key(511)),
              "name": line(root, b"\t" + b"n" * 1023 + b"\tdword\t1"),
              "sz": line(root, b"\tn\tsz\t" + b"a" * 65535),
              "hex": line(root, b"\tn\thex(3)\t" + b"00" * 65536),
              "values": b"".join(line(root, b"\tv%d\tdword\t1" % i) for i in range(512)),
              "keys": b"".join(line(root + b"\\k%d" % i) for i in range(1023))}
        over = {"key": line(key(512)),
                "name": line(root, b"\t" + b"n" * 1024 + b"\tdword\t1"),
                "sz": line(root, b"\tn\tsz\t" + b"a" * 65536),
                "hex": line(root, b"\tn\thex(3)\t" + b"00" * 65537),
                "values": b"".join(line(root, b"\tv%d\tdword\t1" % i) for i in range(513)),
                "keys": b"".join(line(root + b"\\k%d" % i) for i in range(1024)),
                "file": b"#" * (4 << 20) + b"\r\n"}
        for what, data in ok.items():
            with self.subTest(ok=what):
                store = taremote.RegStore.parse(data)
                self.assertEqual(taremote.RegStore.parse(store.format()).format(), store.format())
        self.assertEqual(len(taremote.RegStore.parse(ok["keys"]).keys()), 1024)
        for what, data in over.items():
            with self.subTest(over=what):
                with self.assertRaises(ValueError):
                    taremote.RegStore.parse(data)
        # the writer refuses to make what the reader refuses
        store = taremote.RegStore()
        for i in range(512):
            store.set_dword(taremote.STORE_ROOT, f"v{i}", i)
        with self.assertRaises(ValueError):
            store.set_dword(taremote.STORE_ROOT, "one more", 1)
        store.set_dword(taremote.STORE_ROOT, "V7", 8)       # an existing name, any case: fine
        with self.assertRaises(ValueError):
            store.set(taremote.STORE_ROOT, "big", 3, bytes(65537))

    # -- writing into the test folder
    def test_a_protected_file_without_its_backup_is_not_replaced(self):
        self.win.files.pop((self.FOLDER + r"\ddraw.dll.tacli-original").lower())
        before = bytes(self.win.get(self.FOLDER + r"\ddraw.dll"))
        with tempfile.NamedTemporaryFile() as f:
            f.write(b"new dll")
            f.flush()
            with self.assertRaises(taremote.RemoteError):
                (tacli.Instance("r1").gamedir / "ddraw.dll").upload(Path(f.name))
        self.assertEqual(bytes(self.win.get(self.FOLDER + r"\ddraw.dll")), before)

    def test_the_first_overwrite_of_a_copied_file_keeps_the_players_original(self):
        gpus = self.FOLDER + r"\tagpu_vk.gpus"
        self.main("arm", "r1", "vk.gpus=0 test")
        self.assertEqual(bytes(self.win.get(gpus + ".tacli-original")), b"1 the player's GPU\n")
        self.main("arm", "r1", "vk.gpus=0 again")            # the backup stays the original
        self.main("arm", "r1", "vk.gpus=off")
        self.assertIsNone(self.win.get(gpus))
        self.assertEqual(bytes(self.win.get(gpus + ".tacli-original")), b"1 the player's GPU\n")

    def test_a_copied_file_the_game_rewrote_is_backed_up_from_the_players_folder(self):
        gpus = self.FOLDER + r"\tagpu_vk.gpus"
        self.win.put(gpus, b"1 what the DLL wrote at start\n")
        self.assertEqual(self.main("arm", "r1", "vk.gpus=0 test")[0], 0)
        self.assertEqual(bytes(self.win.get(gpus + ".tacli-original")), b"1 the player's GPU\n")

    def test_a_copied_file_with_no_original_left_anywhere_is_not_replaced(self):
        gpus = self.FOLDER + r"\tagpu_vk.gpus"
        self.win.put(gpus, b"1 what the DLL wrote at start\n")
        self.win.put(self.PLAYER + r"\tagpu_vk.gpus", b"1 the player's new GPU\n")
        code, _, err = self.main("arm", "r1", "vk.gpus=0 test")
        self.assertEqual(code, 1)
        self.assertIn("neither it nor the player's copy", err)
        self.assertEqual(bytes(self.win.get(gpus)), b"1 what the DLL wrote at start\n")

    def test_a_file_tacli_made_gets_no_backup(self):
        self.main("arm", "r1", "gui.on")
        self.main("arm", "r1", "gui.on=off")
        self.assertIsNone(self.win.get(self.FOLDER + r"\tagpu_gui.on.tacli-original"))

    def test_the_crash_report_rotation_keeps_the_players_copy(self):
        self.main("launch", "r1", "--keep-dll")
        self.assertEqual(bytes(self.win.get(self.FOLDER + r"\ErrorLog.txt.tacli-original")),
                         b"the player's crash\n")
        self.assertEqual(bytes(self.win.get(self.FOLDER + r"\ErrorLog.txt.prev")),
                         b"the player's crash\n")

    def test_an_upload_is_checked_by_its_md5(self):
        with tempfile.NamedTemporaryFile() as f:
            f.write(bytes(range(256)) * 5000)
            f.flush()
            (tacli.Instance("r1").gamedir / "ddraw.dll").upload(Path(f.name))
        self.assertEqual(bytes(self.win.get(self.FOLDER + r"\ddraw.dll")), bytes(range(256)) * 5000)

    # -- remote add and rm
    def test_add_copies_into_a_folder_it_marked_first_and_seeds_the_store(self):
        self.win.put(self.PLAYER + r"\maps\x.tnt", b"map")
        code, out, err = self.main("remote", "add", "a1", "--ssh", "tester@example-host",
                                   "--from", self.PLAYER, "--to", r"D:\Test Folder\a1")
        self.assertEqual(code, 0, err)
        meta = self.meta_now("a1")
        self.assertNotIn("state", meta)
        self.assertEqual(bytes(self.win.get(r"D:\Test Folder\a1\maps\x.tnt")), b"map")
        listed = bytes(self.win.get(r"D:\Test Folder\a1\tacli-state\copied.txt")).decode()
        self.assertIn(f"{sha(b'map')} maps\\x.tnt", listed)
        self.assertNotIn("tacli-test-folder.txt", listed)
        self.assertNotIn("registry.txt", listed)
        self.assertIsNotNone(self.win.get(r"D:\Test Folder\a1\ddraw.dll.tacli-original"))
        # the store holds the player's key, read and not written
        store = self.win.store(r"D:\Test Folder\a1")
        ta = taremote.STORE_TA
        self.assertEqual(store.get(ta, "SkirmishMap")[1:], (1, b"the player's map\0"))
        self.assertEqual(store.get(ta + r"\Skirmish", "Player1")[1:], (4, (1).to_bytes(4, "little")))
        self.assertEqual(meta["registry_seed"], {"keys": 3, "values": 3})
        self.assertEqual(self.win.registry_writes, [])
        self.assertIn("seeded from the player's key", out)

    def test_add_with_no_player_key_seeds_an_empty_store(self):
        self.win.key = {}
        code, _, err = self.main("remote", "add", "a1", "--ssh", "tester@example-host",
                                 "--from", self.PLAYER, "--to", r"D:\Test Folder\a1")
        self.assertEqual(code, 0, err)
        self.assertEqual(self.win.store(r"D:\Test Folder\a1").keys(), [])

    def test_an_add_that_fails_half_way_leaves_what_rm_removes(self):
        self.win.robocopy_fails = True
        code, _, err = self.main("remote", "add", "a1", "--ssh", "tester@example-host",
                                 "--from", self.PLAYER, "--to", r"D:\Test Folder\a1")
        self.assertEqual(code, 1)
        self.assertIn("tacli rm a1", err)
        self.assertEqual(self.meta_now("a1")["state"], "adding")
        self.assertIsNotNone(self.win.get(r"D:\Test Folder\a1\tacli-test-folder.txt"))
        self.assertEqual(self.main("launch", "a1", "--keep-dll")[0], 1)
        code, _, err = self.main("rm", "a1")
        self.assertEqual(code, 0, err)
        self.assertFalse(self.win.has_dir(r"D:\Test Folder\a1"))
        self.assertFalse((Path(self.tmp.name) / "a1").exists())
        self.assertEqual(bytes(self.win.get(self.PLAYER + r"\ddraw.dll")), b"x")

    def test_add_refuses_a_folder_reached_through_a_junction(self):
        self.win.reparse.add(r"D:\Linked")
        code, _, err = self.main("remote", "add", "a1", "--ssh", "tester@example-host",
                                 "--from", self.PLAYER, "--to", r"D:\Linked\a1")
        self.assertEqual(code, 1)
        self.assertIn("junction or a link", err)
        self.assertFalse((Path(self.tmp.name) / "a1").exists())
        self.assertFalse(self.win.has_dir(r"D:\Linked\a1"))

    def test_rm_removes_the_test_folder_and_never_the_players(self):
        self.main("launch", "r1", "--keep-dll")
        code, out, err = self.main("rm", "r1", "--force")
        self.assertEqual(code, 0, err)
        self.assertEqual(self.win.procs, [])
        self.assertFalse(self.win.has_dir(self.FOLDER))
        self.assertNotIn("r1", self.win.tasks)
        self.assertEqual(self.win.task_folders, set())      # its last task: the folder goes too
        self.assertIn("removed, as it held no other task", out)
        self.assertEqual(bytes(self.win.get(self.PLAYER + r"\tagpu_vk.gpus")), b"1 the player's GPU\n")
        self.assertEqual(self.win.registry_writes, [])
        self.assertEqual(self.win.key, self.before)


class RemoteProtocol(unittest.TestCase):
    """`Session._send` reads the markers `ps_script` writes: output, an error with
    its type and its (base64) message, a line PowerShell skipped, and a marker of
    another batch."""

    T = "@@0123456789ab"

    def session(self, lines):
        s = taremote.Session("tester@example-host")
        s.token = "0123456789ab"
        s.proc = types.SimpleNamespace(stdin=io.BytesIO())
        for ln in lines:
            s.q.put(ln)
        return s

    def test_output_between_the_markers_is_returned(self):
        s = self.session(["hello", f"{self.T} DONE 1 0", f"{self.T} END 1"])
        self.assertEqual(s._send(["Write-Output 'hello'"], 5), ["hello"])

    def test_an_error_carries_its_type_and_message(self):
        msg = base64.b64encode("Accès refusé".encode()).decode()
        s = self.session([f"{self.T} ERR 1 0 UnauthorizedAccessException {msg}", f"{self.T} END 1"])
        with self.assertRaises(taremote.RemoteError) as cm:
            s._send(["Remove-Item -LiteralPath 'C:\\x'"], 5)
        self.assertIn("Accès refusé", str(cm.exception))
        self.assertEqual(cm.exception.kind, "UnauthorizedAccessException")

    def test_a_missing_done_is_an_error_not_an_empty_answer(self):
        s = self.session([f"{self.T} DONE 1 0", f"{self.T} END 1"])
        with self.assertRaises(taremote.RemoteError) as cm:
            s._send(["Write-Output 1", "Write-Output 2"], 5)
        self.assertIn("did not run statement 1", str(cm.exception))

    def test_another_batchs_markers_are_not_this_ones(self):
        # a late DONE 0 of batch 0 must not stand for batch 1's statement 0
        s = self.session([f"{self.T} DONE 0 0", f"{self.T} END 0", "x", f"{self.T} END 1"])
        with self.assertRaises(taremote.RemoteError) as cm:
            s._send(["Write-Output 'x'"], 5)
        self.assertIn("did not run statement 0", str(cm.exception))

    def machine(self):
        win = FakeWindows(r"D:\Test Folder\p1", r"C:\Games\TA Player")
        taremote._SESSIONS.clear()
        return win

    def test_a_skipped_line_stops_every_line_after_it(self):
        # PowerShell skips a line that does not parse as one line; the lines after it
        # must not run -- a Remove-Item after a skipped check would run unchecked
        win = self.machine()
        ran = []
        win.answer = lambda st, v: ran.append(st) or []
        win.run(["Write-Output 'warm up'"])
        ran.clear()
        script = taremote.ps_script(["Write-Output 'a'", "Write-Output 'b'", "Write-Output 'c'"],
                                    win.token, win.batch + 1)
        lines = script.split("\n")
        win.skip_lines = {next(i for i, ln in enumerate(lines) if "__seq -eq 1" in ln)}
        with self.assertRaises(taremote.RemoteError) as cm:
            win.run(["Write-Output 'a'", "Write-Output 'b'", "Write-Output 'c'"])
        self.assertIn("did not run statement 1", str(cm.exception))
        self.assertEqual(ran, ["Write-Output 'a'"])

    def test_a_wrapped_dotnet_exception_is_reported_by_its_inner_type(self):
        win = self.machine()
        win.put(r"D:\Test Folder\p1\x", b"")
        root = taremote.Remote({"ssh": "tester@example-host", "player": r"C:\Games\TA Player",
                                "folder": r"D:\Test Folder\p1"}).root
        taremote.SESSION_FACTORY, saved = (lambda ssh, key: win), taremote.SESSION_FACTORY
        try:
            with self.assertRaises(FileNotFoundError):
                (root / "missing.log").read_bytes()
        finally:
            taremote.SESSION_FACTORY = saved
            taremote._SESSIONS.clear()

    def test_a_statement_that_fails_stops_the_lines_after_it(self):
        win = self.machine()
        ran = []

        def answer(st, v):
            ran.append(st)
            if "boom" in st:
                raise FakePSError("IOException", "the file is in use")
            return []
        win.answer = answer
        with self.assertRaises(taremote.RemoteError) as cm:
            win.run(["Write-Output 'boom'", "Remove-Item -LiteralPath 'D:\\x'"])
        self.assertEqual(cm.exception.kind, "IOException")
        self.assertNotIn("Remove-Item -LiteralPath 'D:\\x'", ran)


# ----------------------------------------------------------- a local instance's registry

# TA's key as a wine user.reg holds it, with the forms wine writes: dwords, strings with
# escapes, a binary value continued over lines, an expand string, a default value, a key
# with no value, and keys outside the root (a sibling whose name only starts the same).
HIVE = (
    "WINE REGISTRY Version 2\n"
    ";; All keys relative to REGISTRY\\\\User\\\\S-1-5-21-0-0-0-1000\n\n"
    "#arch=win64\n\n"
    "[Software\\\\Cavedog Entertainment\\\\Total Annihilation] 1790456990\n"
    "#time=1dd4dfb5e0d56de\n"
    "\"CDLISTS\"=hex:00,01,02,03,04,05,06,07,08,09,0a,0b,0c,0d,0e,0f,10,11,12,13,14,\\\n"
    "  15,16\n"
    "\"DisplaymodeWidth\"=dword:00000400\n"
    "\"gamespeed\"=dword:00000014\n"
    "\"Nickname\"=\"C2NET0\"\n"
    "\"Game Name\"=\"a \\\"quoted\\\" \\\\ name\"\n"
    "\"Path\"=str(2):\"%TEMP%\\\\x\"\n"
    "@=\"the default\"\n\n"
    "[Software\\\\Cavedog Entertainment\\\\Total Annihilation\\\\Skirmish] 1790368740\n"
    "\"Player0Controller\"=dword:00000001\n"
    "\"Player1Side\"=dword:00000001\n\n"
    "[Software\\\\Cavedog Entertainment\\\\Empty] 1790368740\n\n"
    "[Software\\\\Cavedog Entertainment Else] 1790368740\n"
    "\"x\"=dword:00000001\n\n"
    "[Software\\\\Wine\\\\X11 Driver] 1790368740\n"
    "\"UseXRandR\"=\"N\"\n")


class FakeGame:
    """`wine TotalA.exe` in a local gamedir: logs the run the DLL at gamedir/ddraw.dll would
    log -- a new run header, then its `registry: ` line -- and runs, or ends at attach.
    Every other command (`cp -al`, git) is started for real."""

    REAL_POPEN = tacli.subprocess.Popen

    def __init__(self, test):
        self.test = test
        self.argv = None
        self.env = None
        self.exited = None           # an exit code: the DLL ended the process at attach
        self.says = "served"         # served | refused | real | None (a DLL with no store)
        self.then = R_CLOSED         # what a served run logs next: the -r closure's line
        self.before = []             # lines the store logs before its decision
        self.runs = 0

    def __call__(self, argv, cwd=None, env=None, **kw):
        if list(argv[:2]) != ["wine", "TotalA.exe"]:
            return self.REAL_POPEN(argv, cwd=cwd, env=env, **kw)
        self.argv, self.env, self.runs = list(argv), env, self.runs + 1
        gamedir = Path(cwd)
        dll = (gamedir / "ddraw.dll").read_bytes()
        lines = []
        if tacli.dll_serves_regstore(dll):
            # tagpu_regstore.c's order: no signal is real mode; the folder alone is refused
            # for its missing token before anything looks for a store; then the store
            token = taremote.TEST_TOKEN in argv
            folder = (gamedir / "tacli-state").is_dir()
            store = (gamedir / "tacli-state" / "registry.txt").exists()
            by = ("the -xtacli-test token and the tacli-state folder beside TotalA.exe"
                  if token and folder else "the -xtacli-test token on TotalA.exe's command line"
                  if token else "the tacli-state folder beside TotalA.exe")
            if self.says == "real" or not (token or folder):
                lines = ["registry: real (no -xtacli-test token, and no tacli-state folder "
                         "beside TotalA.exe)"]
            elif not token:
                lines = [f"registry: TEST MODE, entered by {by}, but no -xtacli-test token on "
                         f"the command line: a launch by a tacli from before the per-instance "
                         f"store, or by hand -- launch it with the current tacli: the game is "
                         f"not run"]
            elif not store:
                lines = [f"registry: TEST MODE, entered by {by}, but there is no "
                         f"tacli-state\\registry.txt beside TotalA.exe: the game is not run"]
            elif self.says == "refused":
                lines = [f"registry: TEST MODE, entered by {by}, but tacli-state\\registry.txt "
                         f"did not load whole (the line above says why): the game is not run"]
            else:
                lines = [f"registry: TEST MODE, entered by {by} -- its registry is "
                         f"tacli-state\\registry.txt: 3 keys, 12 values loaded; hooks: "
                         f"TotalA.exe 9 of 9 registry imports, win32.dll 2 of 2"]
                if self.then:
                    lines.append(self.then)
            lines = self.before + lines
            if lines[-1].endswith(taremote.TEST_MODE_REFUSED):
                self.exited = 1
        log = gamedir / "log"
        log.mkdir(exist_ok=True)
        if (log / "tagpu.log").exists():
            (log / "tagpu.log").rename(log / "tagpu.1.log")
        (log / "tagpu.log").write_bytes(
            f"# log: run R{self.runs} part 1 of tagpu.log, started\n".encode()
            + b"".join(ln.encode() + b"\n" for ln in lines) + b"tagpu: attached\n")
        self.test.running = self.exited is None
        return types.SimpleNamespace(pid=4242, poll=lambda: self.exited)


class LocalRegistry(unittest.TestCase):
    """A local instance's TA key is its own registry store, seeded from the template's
    user.reg, which is read and never written; a DLL without the store runs on the shared
    registry, and the launch says so."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        root = Path(self.tmp.name)
        prefix, gamedir = root / "wineprefix", root / "gamedir"
        prefix.mkdir()
        gamedir.mkdir()
        (prefix / "user.reg").write_text(HIVE)
        (gamedir / "TotalA.exe").write_bytes(b"MZ")
        self.hive = prefix / "user.reg"
        dll = root / "ddraw.dll"
        dll.write_bytes(TEST_DLL)
        self.running = False
        self.game = FakeGame(self)
        self.wine = []
        test = self
        for name, value in (
                ("INSTANCES", root / "instances"), ("TEMPLATE_PREFIX", prefix),
                ("TEMPLATE_GAMEDIR", gamedir), ("BUILT_DLL", dll),
                ("run", lambda cmd, **kw: test.wine.append(list(cmd))),
                ("default_display", lambda: ":99"),
                ("screen_size", lambda display=None: (3840, 2160)),
                ("pointer_pos", lambda display: None),
                ("place_window", lambda inst, display: inst.window())):
            self.addCleanup(setattr, tacli, name, getattr(tacli, name))
            setattr(tacli, name, value)
        for name, value in (("pid", lambda inst: 4242 if test.running else None),
                            ("window", lambda inst: (7, 0, 0, 1024, 768) if test.running else None)):
            self.addCleanup(setattr, tacli.Instance, name, getattr(tacli.Instance, name))
            setattr(tacli.Instance, name, value)
        self.addCleanup(setattr, tacli.subprocess, "Popen", tacli.subprocess.Popen)
        tacli.subprocess.Popen = self.game

    def main(self, *argv):
        with contextlib.redirect_stdout(io.StringIO()) as so, \
                contextlib.redirect_stderr(io.StringIO()) as se:
            try:
                tacli.main(list(argv))
                code = 0
            except SystemExit as e:
                code = e.code
        return code, so.getvalue(), se.getvalue()

    def store(self, name="l1"):
        path = tacli.INSTANCES / name / "gamedir" / "tacli-state" / "registry.txt"
        return taremote.RegStore.parse(path.read_bytes())

    def ta_writes(self):
        """Every `wine reg add` of a value under TA's key."""
        return [c for c in self.wine if "Cavedog" in " ".join(c)]

    def use_old_dll(self):
        tacli.BUILT_DLL.write_bytes(b"MZ a build from before the store")

    # -- the seed
    def test_the_hive_reads_every_form_wine_writes(self):
        s = tacli.hive_store(HIVE)
        ta = taremote.STORE_TA
        self.assertEqual([k.decode() for k in s.keys()],
                         [taremote.STORE_ROOT, ta, ta + r"\Skirmish",
                          taremote.STORE_ROOT + r"\Empty"])
        self.assertEqual(s.get(ta, "cdlists")[1:], (3, bytes(range(0x17))))
        self.assertEqual(s.get(ta, "DisplaymodeWidth")[1:], (4, (1024).to_bytes(4, "little")))
        self.assertEqual(s.get(ta, "Game Name")[2], b'a "quoted" \\ name\0')
        self.assertEqual(s.get(ta, "Path")[1:], (2, b"%TEMP%\\x\0"))
        self.assertEqual(s.get(ta, "")[1:], (1, b"the default\0"))
        self.assertEqual(s.get(ta + r"\Skirmish", "Player1Side")[2], (1).to_bytes(4, "little"))
        self.assertEqual(s.values(taremote.STORE_ROOT + r"\Empty"), [])

    def test_the_hive_refuses_what_it_cannot_carry(self):
        head = "WINE REGISTRY Version 2\n\n[Software\\\\Cavedog Entertainment] 1\n"
        tail = "\n[Software\\\\Wine] 1\n"
        self.assertEqual(len(tacli.hive_store(head + '"x"=dword:00000001\n' + tail).keys()), 1)
        for bad in ('"x"=qword:1\n', '"x"="no end\n', '"x"="\\x4e2d"\n', 'junk\n'):
            with self.subTest(bad=bad):
                with self.assertRaisesRegex(ValueError, "line 4"):
                    tacli.hive_store(head + bad + tail)

    def test_a_hive_read_while_wine_rewrites_it_is_refused(self):
        # wine truncates a hive with several links and writes it again front to back:
        # a read sees any prefix of it, and only a key after TA's proves TA's whole
        for cut in (HIVE.index('"Nickname"'), HIVE.index("[Software\\\\Cavedog Entertainment Else]"),
                    0, 10):
            with self.subTest(cut=cut):
                with self.assertRaises(tacli.HiveCut):
                    tacli.hive_store(HIVE[:cut])
        no_ta = HIVE[:HIVE.index("[Software\\\\Cavedog")] + "[Software\\\\Wine] 1\n"
        self.assertEqual(tacli.hive_store(no_ta).keys(), [])         # whole, and no TA key
        self.hive.write_text(HIVE[:HIVE.index('"Nickname"')])
        clock = FakeClock()
        for name in ("time", "sleep"):
            self.addCleanup(setattr, tacli.time, name, getattr(tacli.time, name))
            setattr(tacli.time, name, getattr(clock, name))
        code, _, err = self.main("create", "l1")
        self.assertEqual(code, 1)
        self.assertIn("read cut short five times", err)
        self.assertFalse((tacli.INSTANCES / "l1" / "gamedir" / "tacli-state" / "registry.txt").exists())

    def test_every_cut_of_the_hive_is_refused_as_cut_or_read_whole(self):
        # wine rewrites the hive in place: a read can stop at any byte, mid-line included
        whole = tacli.hive_store(HIVE).format()
        accepted = 0
        for k in range(len(HIVE) + 1):
            with self.subTest(cut=k):
                try:
                    got = tacli.hive_store(HIVE[:k]).format()
                except tacli.HiveCut:
                    continue
                self.assertEqual(got, whole)
                accepted += 1
        self.assertGreater(accepted, 0)
        self.assertEqual(tacli.hive_store(HIVE[:HIVE.index("[Software\\\\Wine")]).format(), whole)

    def test_create_seeds_the_store_and_forces_gamespeed(self):
        before = self.hive.read_bytes()
        code, out, err = self.main("create", "l1")
        self.assertEqual(code, 0, err)
        s = self.store()
        ta = taremote.STORE_TA
        self.assertEqual(s.get(ta, "gamespeed")[2], (10).to_bytes(4, "little"))   # hive: 20
        self.assertEqual(s.get(ta, "Nickname")[2], b"C2NET0\0")
        self.assertEqual(s.get(ta, "CDLISTS")[1], 3)
        self.assertEqual(s.get(ta, "Interface Type")[2], (1).to_bytes(4, "little"))
        self.assertEqual(s.get(ta, "DisplaymodeHeight")[2], (768).to_bytes(4, "little"))
        self.assertIn("registry store created", out)
        self.assertIn(f"seeded from TA's key in {self.hive}", out)
        self.assertIn("gamespeed forced to 10", out)
        self.assertEqual(json.loads((tacli.INSTANCES / "l1" / "instance.json").read_text())
                         ["registry_seed"]["from"], str(self.hive))
        self.assertEqual(self.ta_writes(), [])
        self.assertEqual(self.hive.read_bytes(), before)

    def test_every_prefix_gets_copies_of_the_hives_and_the_template_keeps_one_link(self):
        (self.hive.parent / "drive_c").mkdir()
        (self.hive.parent / "drive_c" / "a.txt").write_text("x")
        self.assertEqual(self.main("create", "a")[0], 0)
        self.assertEqual(self.main("create", "b")[0], 0)
        for name in ("a", "b"):
            prefix = tacli.Instance(name).prefix
            self.assertFalse((prefix / "user.reg").samefile(self.hive))
            self.assertEqual((prefix / "user.reg").read_bytes(), self.hive.read_bytes())
            self.assertTrue((prefix / "drive_c" / "a.txt").samefile(self.hive.parent / "drive_c" / "a.txt"))
            self.assertFalse(list(prefix.glob("*.private-tmp")))
        self.assertEqual(self.hive.stat().st_nlink, 1)
        self.assertNotIn("private_registry", json.loads((tacli.INSTANCES / "a" / "instance.json").read_text()))

    def linked(self, name, create=True):
        """An instance whose prefix links the template's user.reg, as a tacli before the copy made it."""
        if create:
            self.assertEqual(self.main("create", name)[0], 0)
        hive = tacli.Instance(name).prefix / "user.reg"
        hive.unlink()
        os.link(self.hive, hive)
        return hive

    def test_create_refuses_while_another_prefix_links_the_template_hives(self):
        self.linked("old")
        code, _, err = self.main("create", "new")
        self.assertNotEqual(code, 0)
        self.assertIn("still linked by 1 prefix(es): old", err)
        self.assertFalse(tacli.Instance("new").prefix.exists())

    def test_force_gives_a_linked_prefix_its_own_hives_when_it_is_the_only_link(self):
        hive = self.linked("old")
        code, _, err = self.main("create", "old", "--force")
        self.assertEqual(code, 0, err)
        self.assertFalse(hive.samefile(self.hive))
        self.assertEqual(hive.read_bytes(), self.hive.read_bytes())
        self.assertEqual(self.hive.stat().st_nlink, 1)

    def test_force_ends_the_prefixs_wineserver_before_it_copies_the_hives(self):
        self.linked("old")
        order = []
        with patch.object(tacli, "end_prefix_wineserver", lambda inst: order.append("ended") or []), \
             patch.object(tacli, "copy_hives", lambda src, dst: order.append("copied")):
            self.assertEqual(self.main("create", "old", "--force")[0], 0)
        self.assertEqual(order, ["ended", "copied"])

    def test_a_refusal_names_the_way_out(self):
        for name in ("old", "older"):
            self.assertEqual(self.main("create", name)[0], 0)
        for name in ("old", "older"):
            self.linked(name, create=False)
        err = self.main("create", "new")[2]
        self.assertIn("`tacli rm`", err)

    def test_force_refuses_a_linked_prefix_while_another_links_the_template_too(self):
        for name in ("old", "older"):
            self.assertEqual(self.main("create", name)[0], 0)
        for name in ("old", "older"):
            self.linked(name, create=False)
        code, _, err = self.main("create", "old", "--force")
        self.assertNotEqual(code, 0)
        self.assertIn("older", err)

    def test_the_first_launch_of_an_instance_without_a_store_seeds_it(self):
        self.assertEqual(self.main("create", "l1")[0], 0)
        (tacli.INSTANCES / "l1" / "gamedir" / "tacli-state" / "registry.txt").unlink()
        self.hive.write_text(HIVE.replace('"Nickname"="C2NET0"', '"Nickname"="LATER"'))
        code, out, err = self.main("launch", "l1", "--no-restore-pointer")
        self.assertEqual(code, 0, err)
        self.assertIn("registry store created", out)
        self.assertEqual(self.store().get(taremote.STORE_TA, "Nickname")[2], b"LATER\0")

    def test_a_game_launched_inside_a_gpu_run_is_started_through_runlocks_keeper(self):
        # tacli starts its game through runlock.start_game, which inside a run with GPU memory puts it
        # under a keeper holding a seat of the run (runlock.py, A SEAT IS LET GO AFTER ITS GAME:
        # test_runlock.py's Keeper plays the keeper itself) and outside one starts it as it is. The
        # seat is taken away here so that the stand-in game, not wine, is what starts.
        self.assertEqual(self.main("create", "l1")[0], 0)
        seen = []
        real = tacli.runlock.start_game

        def start(argv, what, **kw):
            seen.append((list(argv[:2]), what, tacli.runlock.seated(), kw.get("start_new_session")))
            with patch.object(tacli.runlock, "game_seat", lambda what: None):
                return real(argv, what, **kw)
        held = json.dumps({"slots": 2, "gpu_mib": 1024, "games": 1, "tag": "s03", "resources": [],
                           "path": str(Path(self.tmp.name) / "tareplay.lock"), "cap_mib": 920})
        with patch.object(tacli.runlock, "start_game", start):
            with patch.dict(os.environ, {tacli.runlock.ENV: held}):
                code, _, err = self.main("launch", "l1", "--no-restore-pointer")
            self.assertEqual(code, 0, err)
            self.running = False                                # the game ended
            outside = {k: v for k, v in os.environ.items() if k != tacli.runlock.ENV}
            with patch.dict(os.environ, outside, clear=True):
                code, _, err = self.main("launch", "l1", "--no-restore-pointer")
            self.assertEqual(code, 0, err)
        self.assertEqual(seen, [(["wine", "TotalA.exe"], "l1 (tacli launch)", True, True),
                                (["wine", "TotalA.exe"], "l1 (tacli launch)", False, True)])

    def test_an_existing_store_is_the_instances_and_is_not_reseeded(self):
        self.assertEqual(self.main("create", "l1")[0], 0)
        self.assertEqual(self.main("registry", "l1", "Nickname=MINE")[0], 0)
        code, out, err = self.main("launch", "l1", "--no-restore-pointer")
        self.assertEqual(code, 0, err)
        self.assertNotIn("registry store created", out)
        self.assertEqual(self.store().get(taremote.STORE_TA, "Nickname")[2], b"MINE\0")

    # -- a launch with a DLL that serves the store
    def test_the_launch_values_go_into_the_store_and_never_the_shared_registry(self):
        before = self.hive.read_bytes()
        code, out, err = self.main("launch", "l1", "--res", "800x600", "--map", "Two Continents",
                                   "--player", "0:1:0", "--player", "1:2:1::5000",
                                   "--los", "0", "--mapping", "1", "--no-restore-pointer")
        self.assertEqual(code, 0, err)
        s, ta = self.store(), taremote.STORE_TA
        dword = lambda v: (4, int(v).to_bytes(4, "little"))
        for key, name, want in ((ta, "DisplaymodeWidth", dword(800)),
                                (ta, "DisplaymodeHeight", dword(600)),
                                (ta, "SkirmishMap", (1, b"Two Continents\0")),
                                (ta, "SkirmishLineOfSight", dword(0)),
                                (ta, "SkirmishMapping", dword(1)),
                                (ta, "musicvol", dword(0)), (ta, "PlayMovie", dword(0)),
                                (ta + r"\Skirmish", "Player1Controller", dword(2)),
                                (ta + r"\Skirmish", "Player1Metal", dword(5000)),
                                (ta + r"\Skirmish", "Player0Side", dword(0))):
            with self.subTest(name=name):
                self.assertEqual(s.get(key, name)[1:], want)
        self.assertEqual(self.ta_writes(), [])
        self.assertEqual(self.hive.read_bytes(), before)
        # Wine's own key is still the prefix's
        self.assertIn(["wine", "reg", "add", r"HKCU\Software\Wine\X11 Driver", "/v", "UseXRandR",
                       "/t", "REG_SZ", "/d", "N", "/f"], self.wine)
        # the token first, then --arg's switches; the DLL's own word that it serves the store
        self.assertEqual(self.game.argv[:3], ["wine", "TotalA.exe", taremote.TEST_TOKEN])
        self.assertIn("TA's key: tacli-state/registry.txt, served -- registry: TEST MODE", out)
        self.assertNotIn("SHARED", err)

    def test_the_launch_fails_when_the_dll_refuses_its_run(self):
        self.game.says = "refused"
        code, out, err = self.main("launch", "l1", "--no-restore-pointer")
        self.assertEqual(code, 1)
        self.assertIn("the DLL did not run the game: registry: TEST MODE", err)

    def test_the_launch_fails_on_a_run_that_is_not_in_test_mode(self):
        self.game.says = "real"
        code, out, err = self.main("launch", "l1", "--no-restore-pointer")
        self.assertEqual(code, 1)
        self.assertIn("did not enter test mode", err)
        self.assertIn("the prefix's registry", err)

    def test_the_launch_fails_when_the_run_logs_no_registry_line(self):
        self.assertEqual(self.main("create", "l1")[0], 0)
        clock = FakeClock()
        for name in ("time", "sleep"):
            self.addCleanup(setattr, tacli.time, name, getattr(tacli.time, name))
            setattr(tacli.time, name, getattr(clock, name))
        self.game.says = None
        # a serving DLL that logs nothing: the fake game writes no registry line for it
        real = self.game.__call__

        def silent(argv, **kw):
            proc = real(argv, **kw)
            if list(argv[:2]) != ["wine", "TotalA.exe"]:
                return proc
            log = Path(kw["cwd"]) / "log" / "tagpu.log"
            log.write_bytes(b"".join(ln for ln in log.read_bytes().splitlines(True)
                                     if not ln.startswith(b"registry: ")))
            return proc
        tacli.subprocess.Popen = silent
        code, out, err = self.main("launch", "l1", "--no-restore-pointer", "--timeout", "5")
        self.assertEqual(code, 1)
        self.assertIn("logged no registry line in 5s", err)

    # -- a DLL without the store: the shared registry, said once
    def test_a_dll_without_the_store_runs_on_the_shared_registry_and_says_so(self):
        self.assertEqual(self.main("create", "l1")[0], 0)
        (tacli.INSTANCES / "l1" / "gamedir" / "ddraw.dll").write_bytes(b"MZ an old build")
        code, out, err = self.main("launch", "l1", "--keep-dll", "--res", "800x600",
                                   "--player", "1:2", "--no-restore-pointer")
        self.assertEqual(code, 0, err)
        warnings = [ln for ln in err.splitlines() if "WARNING" in ln]
        self.assertEqual(len(warnings), 1, err)
        self.assertIn("this run uses the SHARED registry", warnings[0])
        self.assertIn("TA's key: the SHARED registry", out)
        self.assertNotIn(taremote.TEST_TOKEN, self.game.argv)
        writes = {(c[3], c[5]): c[9] for c in self.ta_writes()}
        self.assertEqual(writes[(taremote.STORE_TA, "DisplaymodeWidth")], "800")
        self.assertEqual(writes[(taremote.STORE_TA + r"\Skirmish", "Player1Controller")], "2")
        self.assertEqual(writes[(taremote.STORE_TA, "Interface Type")], "1")
        # the store holds them as well: it is still the instance's registry
        self.assertEqual(self.store().get(taremote.STORE_TA, "DisplaymodeWidth")[2],
                         (800).to_bytes(4, "little"))

    def test_a_build_of_this_tree_serves_the_store_after_an_old_one(self):
        self.use_old_dll()
        self.assertEqual(self.main("launch", "l1", "--no-restore-pointer")[0], 0)
        self.assertNotEqual(self.ta_writes(), [])
        self.running, self.wine = False, []
        tacli.BUILT_DLL.write_bytes(TEST_DLL)
        code, out, err = self.main("launch", "l1", "--no-restore-pointer")
        self.assertEqual(code, 0, err)
        self.assertEqual(self.ta_writes(), [])
        self.assertIn(taremote.TEST_TOKEN, self.game.argv)

    def test_the_seed_never_replaces_a_store_another_process_made(self):
        self.assertEqual(self.main("create", "l1")[0], 0)
        inst = tacli.Instance("l1")
        path = tacli.regstore_path(inst)
        mine = path.read_bytes()
        self.assertFalse(tacli._regstore_write(inst, b"# another\r\n", create=True))
        self.assertEqual(path.read_bytes(), mine)
        self.assertEqual(sorted(p.name for p in path.parent.iterdir()),
                         ["registry.txt", "tacli.lock"])      # no temporary left behind

    def test_create_force_keeps_the_store_and_its_record(self):
        self.assertEqual(self.main("create", "l1")[0], 0)
        seed = json.loads((tacli.INSTANCES / "l1" / "instance.json").read_text())["registry_seed"]
        self.assertEqual(self.main("registry", "l1", "Nickname=MINE")[0], 0)
        code, out, err = self.main("create", "l1", "--force")
        self.assertEqual(code, 0, err)
        self.assertNotIn("registry store created", out)
        self.assertEqual(json.loads((tacli.INSTANCES / "l1" / "instance.json").read_text())
                         ["registry_seed"], seed)
        self.assertEqual(self.store().get(taremote.STORE_TA, "Nickname")[2], b"MINE\0")

    def test_a_write_waits_for_another_tacli_holding_the_store(self):
        import threading
        self.assertEqual(self.main("create", "l1")[0], 0)
        held = tacli.regstore_lock(tacli.Instance("l1"))
        done = []
        t = threading.Thread(target=lambda: done.append(self.main("registry", "l1", "gamespeed=5")))
        t.start()
        t.join(0.5)
        self.assertTrue(t.is_alive())
        self.assertEqual(self.store().get(taremote.STORE_TA, "gamespeed")[2], (10).to_bytes(4, "little"))
        held.close()
        t.join(5)
        self.assertEqual(done[0][0], 0, done)
        self.assertEqual(self.store().get(taremote.STORE_TA, "gamespeed")[2], (5).to_bytes(4, "little"))

    def test_the_launch_holds_the_store_until_the_dll_has_it(self):
        taken = []
        real = self.game.__call__

        def game(argv, **kw):
            if list(argv[:2]) == ["wine", "TotalA.exe"]:
                # at the game's start another tacli cannot take the lock
                path = Path(kw["cwd"]) / "tacli-state" / "tacli.lock"
                with open(path, "a") as f:
                    try:
                        tacli.fcntl.flock(f, tacli.fcntl.LOCK_EX | tacli.fcntl.LOCK_NB)
                        taken.append(True)
                    except BlockingIOError:
                        taken.append(False)
            return real(argv, **kw)
        tacli.subprocess.Popen = game
        code, _, err = self.main("launch", "l1", "--no-restore-pointer")
        self.assertEqual(code, 0, err)
        self.assertEqual(taken, [False])
        with open(tacli.INSTANCES / "l1" / "gamedir" / "tacli-state" / "tacli.lock", "a") as f:
            tacli.fcntl.flock(f, tacli.fcntl.LOCK_EX | tacli.fcntl.LOCK_NB)   # released after

    # -- every line of a refused run is reported
    def test_a_refusal_is_reported_with_the_stores_own_reasons(self):
        self.game.says = "refused"
        self.game.before = ["registry: tacli-state\\registry.txt line 3 does not parse",
                            "registry: 1 line(s) of tacli-state\\registry.txt do not parse"]
        code, _, err = self.main("launch", "l1", "--no-restore-pointer")
        self.assertEqual(code, 1)
        self.assertIn("the DLL did not run the game: registry: tacli-state\\registry.txt line 3 "
                      "does not parse | registry: 1 line(s)", err)
        self.assertIn("the game is not run", err)
        self.assertNotIn("before showing a window", err)

    def test_the_minus_r_closures_refusal_after_the_served_line_is_reported(self):
        self.game.then = R_REFUSED
        code, _, err = self.main("launch", "l1", "--no-restore-pointer")
        self.assertEqual(code, 1)
        self.assertIn("the DLL did not run the game: registry: TEST MODE, entered by the "
                      "-xtacli-test token and the tacli-state folder beside TotalA.exe", err)
        self.assertIn(" | " + R_REFUSED, err)
        self.assertNotIn("before showing a window", err)

    def test_the_fake_game_refuses_in_the_dlls_order(self):
        # tagpu_regstore_init: a folder without the token is refused for the token whether
        # or not a store is there (a tacli from before the store launching by hand); the
        # token without a folder, for the store it cannot find
        self.assertEqual(self.main("create", "l1")[0], 0)
        inst = tacli.Instance("l1")
        state = inst.gamedir / "tacli-state"

        def refusal(*token):
            self.game(["wine", "TotalA.exe", *token], cwd=str(inst.gamedir))
            return tacli._registry_refusal(tacli._run_registry_lines(inst, None))

        no_token = ("entered by the tacli-state folder beside TotalA.exe, but no -xtacli-test "
                    "token on the command line")
        self.assertIn(no_token, refusal())
        (state / "registry.txt").unlink()
        self.assertIn(no_token, refusal())
        self.assertIn("entered by the -xtacli-test token and the tacli-state folder beside "
                      "TotalA.exe, but there is no tacli-state\\registry.txt beside TotalA.exe",
                      refusal(taremote.TEST_TOKEN))
        shutil.rmtree(state)
        self.assertIn("entered by the -xtacli-test token on TotalA.exe's command line, but there "
                      "is no tacli-state\\registry.txt", refusal(taremote.TEST_TOKEN))
        self.assertIsNone(refusal())

    # -- the store is the DLL's while the game runs
    def test_nothing_writes_the_store_while_the_game_runs(self):
        self.assertEqual(self.main("launch", "l1", "--no-restore-pointer")[0], 0)
        path = tacli.INSTANCES / "l1" / "gamedir" / "tacli-state" / "registry.txt"
        before = path.read_bytes()
        code, _, err = self.main("registry", "l1", "gamespeed=20")
        self.assertEqual(code, 1)
        self.assertIn("is running", err)
        code, out, _ = self.main("launch", "l1", "--map", "Other")
        self.assertEqual(code, 0)
        self.assertIn("already running", out)
        code, _, err = self.main("create", "l1", "--force")
        self.assertEqual(code, 1)
        self.assertEqual(path.read_bytes(), before)

    # -- the verb that reads and sets it
    def test_registry_reads_and_sets_the_instances_values(self):
        self.assertEqual(self.main("create", "l1")[0], 0)
        code, out, _ = self.main("registry", "l1", "gamespeed", "Skirmish\\Player0Controller",
                                 "nosuch")
        self.assertEqual(code, 0)
        self.assertEqual(out.splitlines(), ["gamespeed = dword 10",
                                            "Skirmish\\Player0Controller = dword 1",
                                            "nosuch = absent"])
        code, out, err = self.main("registry", "l1", "damagebars=1", "Nickname=12",
                                   "gamespeed=0x14", "SkirmishMap=Two Continents")
        self.assertEqual(code, 0, err)
        s, ta = self.store(), taremote.STORE_TA
        self.assertEqual(s.get(ta, "damagebars")[1:], (4, (1).to_bytes(4, "little")))
        self.assertEqual(s.get(ta, "Nickname")[1:], (1, b"12\0"))    # an sz stays an sz
        self.assertEqual(s.get(ta, "gamespeed")[2], (20).to_bytes(4, "little"))
        code, _, err = self.main("registry", "l1", "gamespeed=fast")
        self.assertEqual(code, 1)
        self.assertIn("a dword is", err)
        for zero in ("gamespeed=010", "newvalue=007"):
            with self.subTest(zero=zero):
                code, out, err = self.main("registry", "l1", zero)
                self.assertEqual(code, 1)
                self.assertIn("without a leading zero", err)
                self.assertNotIn("Traceback", err)
        self.assertEqual(self.main("registry", "l1", "Nickname=007")[0], 0)   # an sz stays text
        self.assertEqual(self.store().get(taremote.STORE_TA, "Nickname")[2], b"007\0")
        code, _, err = self.main("registry", "l1", "CDLISTS=1")
        self.assertEqual(code, 1)
        self.assertIn("dword and sz values only", err)
        code, out, _ = self.main("registry", "l1", "--json")
        rows = json.loads(out)["values"]
        self.assertIn({"key": "", "name": "gamespeed", "type": 4, "value": 20,
                       "shown": "dword 20"}, rows)
        self.assertEqual(self.hive.read_text(), HIVE)


class AwaitRegistryLine(unittest.TestCase):
    """The wait for the DLL's word reads the log as the DLL writes it, a line at a time:
    only `registry: real` says the run is not in test mode, and the store's reasons,
    logged before the refusal they lead to, are polled past."""

    SERVED = ("registry: TEST MODE, entered by the -xtacli-test token and the tacli-state "
              "folder beside TotalA.exe -- its registry is tacli-state\\registry.txt: 3 keys, "
              "79 values loaded; hooks: TotalA.exe 9 of 9 registry imports, win32.dll 2 of 2")
    REASON = "registry: tacli-state\\registry.txt line 3 does not parse"
    REFUSED = ("registry: TEST MODE, entered by the -xtacli-test token and the tacli-state "
               "folder beside TotalA.exe, but tacli-state\\registry.txt did not load whole "
               "(the line above says why): the game is not run")

    def wait(self, *polls, timeout=5.0):
        """Run _await_registry_line against a log that reads as `polls`, one per poll,
        the last repeated; (exit code, stderr, the value returned, polls made)."""
        clock, seen = FakeClock(), []
        for name in ("time", "sleep"):
            self.addCleanup(setattr, tacli.time, name, getattr(tacli.time, name))
            setattr(tacli.time, name, getattr(clock, name))

        def lines(inst, old):
            seen.append(1)
            return polls[min(len(seen), len(polls)) - 1]
        self.addCleanup(setattr, tacli, "_run_registry_lines", tacli._run_registry_lines)
        tacli._run_registry_lines = lines
        self.addCleanup(setattr, tacli, "_log_key", tacli._log_key)
        tacli._log_key = lambda inst: ("R7", 0)
        inst = types.SimpleNamespace(name="l1")
        got = None
        with contextlib.redirect_stderr(io.StringIO()) as se:
            try:
                got = tacli._await_registry_line(inst, None, clock.time() + timeout, timeout,
                                                 "the registry every instance shares")
                code = 0
            except SystemExit as e:
                code = e.code
        return code, se.getvalue(), got, len(seen)

    def test_a_reason_before_its_refusal_is_polled_past(self):
        code, err, _, n = self.wait(None, [self.REASON], [self.REASON],
                                    [self.REASON, self.REFUSED])
        self.assertEqual(code, 1)
        self.assertEqual(n, 4)
        self.assertIn("the DLL did not run the game: " + self.REASON + " | " + self.REFUSED, err)
        self.assertNotIn("did not enter test mode", err)

    def test_only_a_real_line_says_the_run_is_not_in_test_mode(self):
        real = "registry: real (no -xtacli-test token, and no tacli-state folder beside TotalA.exe)"
        code, err, _, _ = self.wait([real])
        self.assertEqual(code, 1)
        self.assertIn(f"did not enter test mode ({real}); the game may be using the registry "
                      f"every instance shares", err)

    def test_the_served_line_is_returned_once_minus_r_is_closed(self):
        code, _, got, n = self.wait([self.SERVED], [self.SERVED, R_CLOSED])
        self.assertEqual((code, got, n), (0, self.SERVED, 2))

    def test_reasons_with_no_decision_by_the_deadline_end_the_launch(self):
        code, err, _, _ = self.wait([self.REASON])
        self.assertEqual(code, 1)
        self.assertIn("the DLL's run R7 logged no decision on the store in 5s", err)


class AbRefusals(unittest.TestCase):
    """`tacli ab` stops waiting on the lines tagpu_vk.c logs when an arming captured
    nothing, spelled as the DLL spells them."""

    def test_every_refusal_line_is_recognised(self):
        for line in (
                "vk: 2 A/B levers claimed this frame and 3 passes drew into it - nothing captured. "
                "A Vulkan frame carries every armed pass at once",
                "vk: a world pass claimed the A/B and this frame has no world target - its "
                "capture is the gw*ss world target and the only image here is the window's "
                "client rect, which tools/vk-ab.py refuses as two sizes. Nothing captured; the "
                "line above says why the target stood down.",
                "vk: the A/B asked for a capture and this surface's images do not carry "
                "TRANSFER_SRC - nothing captured",
                "vk: the A/B capture was lost to a resize - no tagpu_<pass>_vk.ppm this arming",
                "vk: the A/B capture was lost to a device loss AND the device would not go idle",
                "vk: ab: tagpu_gui_vk.ppm could not be removed (error 32) - this arming is "
                "REFUSED rather than risk the file",
                "vk: ab: \"xyz\" is not one of the eight ported passes - nothing unlinked and "
                "no claim granted"):
            with self.subTest(line=line[:40]):
                self.assertTrue(tacli.AB_REFUSED_RX.search(line))

    def test_a_capture_line_is_not_a_refusal(self):
        self.assertFalse(tacli.AB_REFUSED_RX.search("vk: shot: wrote tagpu_gui_vk.ppm, 1920x1080"))


class ForkResults(unittest.TestCase):
    def test_nonce_matches_its_own_split_crlf_result(self):
        token = "0123456789abcdef0123456789abcdef"
        with tempfile.TemporaryDirectory() as d:
            gamedir = Path(d)
            (gamedir / "replays").mkdir()
            recording = gamedir / "replays" / "forks.imprec"
            recording.touch()
            inst = Mock(gamedir=gamedir)
            inst.running.return_value = True
            reply = f"replay: forks replays\\forks.imprec: done: exported timeline 3 [request={token}]\r\n"
            unrelated = "replay: forks replays\\forks.imprec: done: touched timeline 0 [request=-]\r\n"
            chunks = iter([unrelated, reply[:45], reply[45:]])
            cursor = Mock()
            cursor.text.side_effect = lambda **kw: next(chunks, "")
            args = types.SimpleNamespace(recording=str(recording), action="export", id=3,
                                         output="export3", name="test", timeout=2, json=True)
            with patch.object(tacli, "_tarec") as reader, \
                 patch.object(tacli, "Instance", return_value=inst), \
                 patch.object(tacli, "_log_cursor", return_value=cursor), \
                 patch.object(tacli, "out") as output, \
                 patch("uuid.uuid4", return_value=types.SimpleNamespace(hex=token)), \
                 patch.object(tacli.time, "sleep"):
                reader.return_value.file_segments.return_value = ([], None)
                tacli.cmd_replay_forks(args)
                result = output.call_args.args[0]
                self.assertTrue(result["done"])
                self.assertEqual(result["detail"], "exported timeline 3")
            self.assertIn(f'forks @{token} "forks" export 3 "export3"',
                          (gamedir / tacli.REPLAY_TRIGGER).read_text())


class LaunchHold(unittest.TestCase):
    """THE LAUNCH'S HOLD (tagpu_replay.c): on a held launch the takeover's wait returns at its line
    once the hold's line is seen, in either order, since the fork's recording starts only after
    `resume`; on any other it still waits for the recording's line."""

    TAKEN = ("replay: rec: taken over at GameTime 1771 as player 0, difficulty 0, in 1231 ms "
             "(read 1094, rebuild 136, AI 1, passability 119); units 4 killed, 1340 made, 0 "
             "refused; orders 1325 built, 2 adopted, 0 resumed, 0 bounded, 0 units' lists torn "
             "down; seats 0=human 1=ai; timeline 1 (parent 0) is recorded from GameTime 1771")
    HOLD = "pause: paused at GameTime 18 (the launch's hold)"
    RECORDING = ("recorder: recording timeline 1 of replays\\rec.imprec from GameTime 1771 "
                 "(parent 0)")

    def wait(self, first, later=(), held=True, timeout=5):
        inst = Mock()
        inst.running.return_value = True
        chunks = iter(later)
        clock = iter(range(0, 1000))
        with patch.object(tacli.time, "sleep"), \
             patch.object(tacli.time, "time", side_effect=lambda: next(clock)):
            return tacli._replay_takeover_wait(inst, "rec", lambda: next(chunks, []),
                                               list(first), timeout, held=held)

    def test_held_returns_at_the_takeover_once_the_hold_was_seen_before_it(self):
        got = self.wait([self.HOLD], [[self.TAKEN]])
        self.assertTrue(got["taken"])
        self.assertEqual(got["at"], 1771)
        self.assertEqual(got["held"], self.HOLD)
        self.assertNotIn("recording", got)
        self.assertNotIn("timeout", got)

    def test_held_waits_for_a_hold_that_follows_the_takeover(self):
        got = self.wait([self.TAKEN], [[], [self.HOLD]])
        self.assertEqual(got["held"], self.HOLD)
        self.assertNotIn("timeout", got)

    def test_held_without_its_hold_line_names_the_hold(self):
        got = self.wait([self.TAKEN], held=True)
        self.assertEqual(got["timeout"], "no line of the launch's hold in 5s")

    def test_unheld_still_waits_for_the_recording(self):
        got = self.wait([self.HOLD, self.TAKEN], [[], [self.RECORDING]], held=False)
        self.assertEqual(got["file"], "replays\\rec.imprec")
        self.assertNotIn("timeout", got)

    def test_a_held_seek_returns_at_its_arrival_with_the_dump_pending(self):
        inst = Mock()
        inst.running.return_value = True
        first = ["replay: rec: at GameTime 1471, sought from GameTime 18 in 900 ms (read 880, "
                 "rebuild 20); units 4 killed, 1000 made, 0 refused",
                 "replay: rec: the seek to 1471 wrote: 0 units left alive by the kills"]
        with patch.object(tacli.time, "sleep"):
            got = tacli._replay_seek_wait(inst, "rec", 1471, "f1771", lambda: [], first, 5,
                                          held=True)
        self.assertTrue(got["arrived"])
        self.assertIn("dump_pending", got)
        self.assertNotIn("timeout", got)


class PrefixLeftovers(unittest.TestCase):
    """What end_prefix_wineserver reports: the prefix's processes by their exact WINEPREFIX,
    without the server and Wine's own services."""

    def proc(self, comm, pid=10):
        return {"pid": pid, "comm": comm, "ppid": 1, "started": "20:47:31", "leader": "S",
                "threads": 4}

    def test_the_server_and_wines_services_are_not_leftovers(self):
        procs = [self.proc(c, i) for i, c in enumerate(
            ("wineserver", "wineserver64", "services.exe", "winedevice.exe", "plugplay.exe",
             "explorer.exe", "svchost.exe", "rpcss.exe", "TotalA.exe", "dplaysvr.exe",
             "semhold.exe"))]
        self.assertEqual([p["comm"] for p in tacli.stale_listing(procs)],
                         ["TotalA.exe", "dplaysvr.exe", "semhold.exe"])

    def test_the_description_names_each_and_says_none_for_nothing(self):
        self.assertEqual(tacli.describe_processes([]), "none")
        self.assertEqual(tacli.describe_processes([self.proc("TotalA.exe", 7)]),
                         "TotalA.exe pid 7 ppid 1 started 20:47:31 leader S threads 4")

    def test_the_listing_matches_the_prefix_exactly(self):
        prefix = Path(tempfile.mkdtemp(prefix="tacli-test-prefix-"))
        self.addCleanup(shutil.rmtree, prefix, ignore_errors=True)
        procs = []
        for value in (str(prefix), str(prefix) + "x"):
            p = subprocess.Popen(["sleep", "30"], env=dict(os.environ, WINEPREFIX=value))
            self.addCleanup(p.wait)
            self.addCleanup(p.kill)
            procs.append(p)
        found = tacli.prefix_processes(prefix)
        self.assertEqual([p["pid"] for p in found], [procs[0].pid])
        self.assertEqual(found[0]["comm"], "sleep")
        self.assertEqual(found[0]["threads"], 1)

    def test_the_listing_knows_the_prefix_by_any_name_of_it(self):
        base = Path(tempfile.mkdtemp(prefix="tacli-test-prefix-"))
        self.addCleanup(shutil.rmtree, base, ignore_errors=True)
        prefix = base / "prefix"
        prefix.mkdir()
        (base / "link").symlink_to(prefix)
        named = [(str(prefix) + "/", None), (str(base / "link"), None), ("prefix", base)]
        pids = []
        for value, cwd in named:
            p = subprocess.Popen(["sleep", "30"], env=dict(os.environ, WINEPREFIX=value), cwd=cwd)
            self.addCleanup(p.wait)
            self.addCleanup(p.kill)
            pids.append(p.pid)
        self.assertEqual(sorted(p["pid"] for p in tacli.prefix_processes(prefix)), sorted(pids))



class DumpLines(unittest.TestCase):
    """dump_written_rx and dump_refused_rx against the lines the recorder actually writes: every
    tagpu_logf format of tagpu_recorder.c that names a dump, rendered with sample arguments. A
    changed format fails here, not as a dump nobody saw in a game."""

    SRC = Path(__file__).resolve().parents[1] / "tagpu" / "ddraw" / "src" / "tagpu_recorder.c"
    CALL = re.compile(r'tagpu_logf\(((?:\s*"(?:[^"\\]|\\.)*")+)')
    LIT = re.compile(r'"((?:[^"\\]|\\.)*)"')
    CONV = re.compile(r"%(\.\*)?[-+ #0-9]*(?:l|ll|h)?([sdux])")

    def formats(self):
        text = self.SRC.read_text(encoding="latin-1")
        out = []
        for m in self.CALL.finditer(text):
            fmt = "".join(self.LIT.findall(m.group(1)))
            if re.match(r"recorder: (frame )?dump[ :]", fmt):
                out.append(fmt)
        return out

    def render(self, fmt, name):
        first = [True]

        def arg(m):
            if m.group(2) == "s" or m.group(1):
                if first[0]:
                    first[0] = False
                    return name
                return "replays\\dump-x.bin"
            return "331"
        return self.CONV.sub(arg, fmt.replace("%%", "%"))

    def classify(self, fmt):
        if " armed for GameTime " in fmt:
            return "armed"
        if "the dump leaves" in fmt:
            return "note"
        if "bytes of records" in fmt:
            return "written"
        return "refused"

    def test_every_dump_format_is_classified_by_the_patterns(self):
        fmts = self.formats()
        kinds = {self.classify(f) for f in fmts}
        self.assertEqual(kinds, {"armed", "note", "written", "refused"}, fmts)
        written = re.compile(tacli.dump_written_rx("e0"))
        refused = re.compile(tacli.dump_refused_rx("e0"))
        for fmt in fmts:
            line = self.render(fmt, "e0")
            kind = self.classify(fmt)
            self.assertEqual(bool(written.search(line)), kind == "written", line)
            self.assertEqual(bool(refused.search(line)), kind == "refused", line)

    def test_the_written_line_gives_its_gametime_and_path(self):
        frame = ("recorder: frame dump calibfeat at GameTime 120 (iteration 121) -> "
                 "replays\\dump-calibfeat.bin (8962308 bytes of records); 0 records with a body "
                 "past 0xFFFF bytes not written")
        m = re.search(tacli.dump_written_rx("calibfeat"), frame)
        self.assertEqual((m["t"], m["iteration"], m["path"], m["bytes"]),
                         ("120", "121", "replays\\dump-calibfeat.bin", "8962308"))
        armed = ("recorder: dump w331 at GameTime 331 -> replays\\dump-w331.bin (100 bytes of "
                 "records); 0 records with a body past 0xFFFF bytes not written")
        m = re.search(tacli.dump_written_rx("w331"), armed)
        self.assertEqual((m["t"], m["iteration"]), ("331", None))

    def test_another_dumps_line_is_not_this_ones(self):
        line = ("recorder: frame dump e01 at GameTime 5 (iteration 6) -> replays\\dump-e01.bin "
                "(9 bytes of records); 0 records with a body past 0xFFFF bytes not written")
        self.assertIsNone(re.search(tacli.dump_written_rx("e0"), line))


class KnownGame(unittest.TestCase):
    """Instance.pid: the game an Instance has found answers for itself while its pid keeps the
    start time it had, so one Instance serves every call of a harness without a listing each;
    a pid another process has taken since, or a zombie, is listed again."""

    STAT = ("4242 (TotalA.exe) {state} 1 4242 4242 0 -1 4194560 100 0 0 0 5 6 0 0 20 0 9 0 "
            "{start} 1000 200 18446744073709551615")

    def test_the_stat_line_gives_a_live_totala_its_start(self):
        self.assertEqual(tacli._totala_start(self.STAT.format(state="S", start=777)), 777)
        self.assertIsNone(tacli._totala_start(self.STAT.format(state="Z", start=777)))
        self.assertIsNone(tacli._totala_start(
            self.STAT.format(state="S", start=777).replace("TotalA.exe", "wineserver")))
        self.assertEqual(tacli._totala_start(self.STAT.format(state="R", start=5)), 5)

    def test_a_pid_is_listed_again_only_when_its_process_changed(self):
        listings, starts = [], {4242: 100}

        def listing():
            listings.append(1)
            return {tacli.prefix_key(inst.prefix): 4242}

        with tempfile.TemporaryDirectory() as d, patch.object(tacli, "INSTANCES", Path(d)), \
                patch.object(tacli, "totala_by_prefix", listing), \
                patch.object(tacli, "_proc_totala_start", lambda pid: starts.get(pid)):
            inst = tacli.Instance("k1")
            self.assertEqual([inst.pid(), inst.pid(), inst.pid()], [4242] * 3)
            self.assertEqual(len(listings), 1, "the game found answers for itself")
            starts[4242] = 900          # the game exited and another took its pid
            self.assertEqual(inst.pid(), 4242)
            self.assertEqual(len(listings), 2)
            self.assertEqual(inst.pid(), 4242)
            self.assertEqual(len(listings), 2)
            del starts[4242]            # gone: listed again, and not running
            listing_none = lambda: listings.append(1) or {}
            with patch.object(tacli, "totala_by_prefix", listing_none):
                self.assertFalse(inst.running())
            self.assertEqual(len(listings), 3)



class ReplayStalled(unittest.TestCase):
    """A replay start that never logs its verdict says where the game stood (_replay_stalled)."""

    def stalled(self, seen, snap):
        with patch.object(tacli, "_ui_snapshot", lambda inst, timeout=0, soft=False: snap):
            return tacli._replay_stalled(None, seen, 180)

    def test_a_load_that_never_left_is_named_with_the_screen_and_the_last_lines(self):
        seen = ["input: batch 1 done: 4 events",
                "packet: loader thread 292 entered 0x497C70 (entry #1; game thread 272)",
                "impai: menus side=0 builders=53"]
        text = self.stalled(seen, {"gui": "SKIRMISH"})
        self.assertIn("no `replay: playing` in 180s: on screen SKIRMISH;", text)
        self.assertIn("the loader thread entered and has not left", text)
        self.assertIn("3 log line(s) since the request", text)
        self.assertIn("impai: menus side=0 builders=53", text)

    def test_a_load_that_left_and_a_game_with_no_ui_answer(self):
        seen = ["packet: loader thread 292 entered 0x497C70 (entry #1)",
                "packet: loader thread 292 leaving 0x497C70 (load flags 0x0003)"]
        text = self.stalled(seen, None)
        self.assertIn("on screen no answer to a UI snapshot in 5 s", text)
        self.assertIn("the loader thread entered and left", text)

    def test_no_line_at_all(self):
        text = self.stalled([], {"gui": "MAINMENU"})
        self.assertIn("no loader-thread line since the request", text)
        self.assertIn("(no line since the request)", text)

if __name__ == "__main__":
    unittest.main()
