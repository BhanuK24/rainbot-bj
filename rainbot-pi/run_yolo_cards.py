"""Rainbot card client: camera -> YOLO -> UART -> PSoC blackjack engine.

  python run_yolo_cards.py            live camera
  python run_yolo_cards.py --fake     no camera/model, send a scripted hand
  python run_yolo_cards.py --selftest logic checks, no hardware needed

Live keys (type + Enter): r = reshuffle (sends "reset"), q = quit.
Protocol: see ece453-mtb-freertos-app/source/app_hw/task_pi_uart.h
The old detector-only demo is run_yolo_cards_demo.py.
"""
import argparse
import ast
import math
import select
import sys
import time

MODEL_PATH = "models/playing_cards.onnx"
FRAME_W, FRAME_H = 640, 480  # 4:3 crops sides of the 16:9 sensor (no stretch); full height kept via sensor mode below
CONF_THRESHOLD = 0.50
IOU_THRESHOLD = 0.45

MERGE_PX = 160       # same label closer than this = one card (its two corner indices, ~140 px apart)
CONFIRM = 4          # consecutive frames a card must be seen before it is sent
MISS_MAX = 30        # frames a card may vanish (hand over it) before it is forgotten, ~18 s
MAX_TRIES = 5        # times a card the PSoC rejected is offered again
FLIP_PX = 150        # a different label this close to a card that just went missing = same card misread
FLIP_MISS = 5        # frames a card may be unseen and still "own" its spot against a label flip
MOVE_MISS = 8        # a counted card gone this many frames or fewer that shows up elsewhere was moved, not dealt
SAME_RANK_PX = 170   # same rank, other suit, this close = one card read two ways (corners are ~140 px apart)
ON_TOP_PX = 40       # another label this close to a counted card's corner = that corner misread
DEALER_FRAC = 0.5    # card center above this fraction of frame height = dealer's

BAUD = 115200
REPLY_TIMEOUT = 1.0  # s per attempt (PSoC's own timeout is 0.5 s)
RETRIES = 3


# ---------------------------------------------------------------- tracking
def merge(dets):
    """dets [(label, x, y, conf)] -> one (label, x, y, corner_points) per physical card.
    ponytail: greedy radius merge; two identical cards closer than MERGE_PX
    collapse into one. Shrink MERGE_PX if the table layout needs it."""
    groups = []
    for label, x, y, _ in sorted(dets, key=lambda d: -d[3]):
        for g in groups:
            if g["label"] == label and math.hypot(x - g["x0"], y - g["y0"]) < MERGE_PX:
                g["pts"].append((x, y))
                break
        else:
            groups.append({"label": label, "x0": x, "y0": y, "pts": [(x, y)]})
    return [(g["label"],
             sum(p[0] for p in g["pts"]) / len(g["pts"]),
             sum(p[1] for p in g["pts"]) / len(g["pts"]), g["pts"]) for g in groups]


class Tracker:
    """Turns per-frame detections into one 'new card' event per physical card."""

    def __init__(self, split_y, confirm=CONFIRM, miss_max=MISS_MAX):
        self.split_y, self.confirm, self.miss_max = split_y, confirm, miss_max
        self.tracks = []

    def _near(self, t, label, x, y, sent):
        """Other-label track at this spot, recently unseen (a flip) or live and unsent (a rival)."""
        return (t["label"] != label and t["sent"] == sent and t["missed"] <= FLIP_MISS
                and math.hypot(t["x"] - x, t["y"] - y) < FLIP_PX)

    def update(self, dets):
        """dets [(label, x, y[, corner_points])] -> newly confirmed [(label, 'P'|'D', y)]
        Misreads of a card that sits still show up as a different label at the same spot:
        a spot whose sent card just went unseen ignores them, and between two unsent rivals
        the label seen more often overall wins."""
        new, used = [], set()
        corners = [d[3] if len(d) > 3 else [d[1:3]] for d in dets]
        dets = [d[:3] for d in dets]
        for t in self.tracks:
            best = None
            for i, (label, x, y) in enumerate(dets):
                if i in used or label != t["label"]:
                    continue
                d = math.hypot(x - t["x"], y - t["y"])
                if d < MERGE_PX and (best is None or d < best[0]):
                    best = (d, i)
            if best:
                used.add(best[1])
                t["x"], t["y"] = dets[best[1]][1:]
                t["pts"] = corners[best[1]]
                # remember every corner seen; ones now far from the card mean it was moved
                t["spots"] = [q for q in t["spots"] if math.dist(q, (t["x"], t["y"])) < MERGE_PX
                              and all(math.dist(q, p) >= ON_TOP_PX / 2 for p in t["pts"])] + t["pts"]
                t["seen"] += 1
                t["hits"] += 1
                t["ysum"] += t["y"]
                t["missed"] = 0
            else:
                t["missed"] += 1
                if not t["sent"]:
                    t["seen"], t["ysum"] = 0, 0  # flicker must be consecutive
        for t in self.tracks:
            if t["sent"] or t["seen"] < self.confirm:
                continue
            x, y = t["x"], t["y"]
            if any(self._near(o, t["label"], x, y, True) and o["missed"] > 0 for o in self.tracks):
                continue  # flip of a card already counted
            if any(self._near(o, t["label"], x, y, False) and o["hits"] > t["hits"] for o in self.tracks):
                continue  # a rival label has been seen more here
            if any(o["sent"] and o["label"] != t["label"] and o["missed"] <= FLIP_MISS
                   and any(math.dist(p, q) < ON_TOP_PX for p in t["pts"] for q in o["spots"])
                   for o in self.tracks):
                continue  # sits on a counted card's corner: misread, even if that card is still visible
            # One card whose two corners read as different suits (JD + JH).
            # ponytail: also hides a real same-rank pair laid closer than SAME_RANK_PX.
            if any(o["sent"] and o["label"] != t["label"] and o["label"][:-1] == t["label"][:-1]
                   and o["missed"] <= FLIP_MISS and (o["y"] < self.split_y) == (y < self.split_y)
                   and math.hypot(o["x"] - x, o["y"] - y) < SAME_RANK_PX for o in self.tracks):
                continue
            t["sent"] = True
            y = t["ysum"] / t["seen"]  # mean y: a card on the split line can't flip owner on one frame
            new.append((t["label"], "D" if y < self.split_y else "P", y))
        self.tracks = [t for t in self.tracks if t["missed"] <= self.miss_max]
        for i, (label, x, y) in enumerate(dets):
            # Slid to a new spot (splitting a pair): move its track, don't count it again.
            # ponytail: also skips an identical rank+suit dealt just as the first one is hidden.
            moved = next((o for o in self.tracks if i not in used and o["sent"]
                          and o["label"] == label and 0 < o["missed"] <= MOVE_MISS), None)
            if moved:
                moved.update(x=x, y=y, missed=0, pts=corners[i], spots=list(corners[i]))
                continue
            if i not in used and not any(self._near(o, label, x, y, True) and o["missed"] > 0 for o in self.tracks):
                self.tracks.append(
                    {"label": label, "x": x, "y": y, "seen": 1, "hits": 1, "ysum": y, "missed": 0, "sent": False, "tries": 0,
                     "pts": corners[i], "spots": list(corners[i])})
        return new

    def unsend(self, label, y):
        """The PSoC rejected this card (e.g. wrong phase): offer it again after CONFIRM more frames."""
        c = [t for t in self.tracks if t["label"] == label and t["sent"]]
        if c:
            t = min(c, key=lambda t: abs(t["y"] - y))
            t["tries"] += 1
            if t["tries"] < MAX_TRIES:
                t["sent"], t["seen"], t["ysum"] = False, 0, 0

    def adopt(self):
        """Mark everything currently tracked as already counted (script restarted mid-round)."""
        for t in self.tracks:
            t["sent"] = True


# ---------------------------------------------------------------- UART link
class Link:
    """Sends cards to the PSoC, which does all the counting."""

    def __init__(self, ser):
        self.ser = ser
        self.seq = int(time.time()) % 100000 + 1  # nonzero, differs per boot (PSoC drops seq == last_seq)
        self.shuffled = False  # set when the PSoC reshuffles on its own

    def _line(self):
        r = self.ser.readline().decode(errors="replace").split()
        if r == ["shuffled"]:
            self.shuffled = True
        return r

    def poll(self):
        """Read anything the PSoC sent unprompted. True once after a reshuffle."""
        while self.ser.in_waiting:
            self._line()
        was, self.shuffled = self.shuffled, False
        return was

    def _txrx(self, line, seq):
        for _ in range(RETRIES):  # same seq on retry: the PSoC ignores a repeat
            while self.ser.in_waiting:  # drop stale replies, but not a "shuffled" notice
                self._line()
            self.ser.write((line + "\n").encode())
            end = time.time() + REPLY_TIMEOUT
            while time.time() < end:
                r = self._line()
                if r and (r[0] == "err" or (r[0] == "ok" and r[1] == str(seq))):
                    return r
        return None

    def card(self, label, owner):
        self.seq += 1
        r = self._txrx(f"card {label} {owner} {self.seq}", self.seq)
        if r is None:
            print(f"! no reply for {label} {owner}; it may not have been counted")
            return None  # not False: run_camera only re-offers on False (rejected), and a silent PSoC may have got it
        if r[0] == "err":
            print(f"! {label} {owner} rejected: {' '.join(r[1:])}")  # caller offers it again via Tracker.unsend
            return False
        print(f"{label} {owner} seq={self.seq} ok")
        return True

    def reset(self):
        r = self._txrx("reset", 0)
        print("shoe reset" if r and r[0] == "ok" else f"! reset failed: {r}")


# ---------------------------------------------------------------- camera
def detections():
    """Yields [(label, x, y, conf)] in frame pixels, one list per camera frame."""
    import cv2
    import numpy as np
    import onnxruntime as ort
    from picamera2 import Picamera2

    opts = ort.SessionOptions()
    opts.intra_op_num_threads = 4
    opts.execution_mode = ort.ExecutionMode.ORT_SEQUENTIAL
    opts.graph_optimization_level = ort.GraphOptimizationLevel.ORT_ENABLE_ALL
    session = ort.InferenceSession(MODEL_PATH, opts, providers=["CPUExecutionProvider"])
    inp = session.get_inputs()[0]
    _, _, net_h, net_w = inp.shape
    names = session.get_modelmeta().custom_metadata_map.get("names")
    classes = ast.literal_eval(names) if names else None
    if classes is None:
        ranks = ["10", "2", "3", "4", "5", "6", "7", "8", "9", "A", "J", "K", "Q"]
        classes = dict(enumerate(r + s for r in ranks for s in "CDHS"))

    cam = Picamera2()
    # Force the binned full-FOV mode; otherwise libcamera picks the cropped 1536x864 mode.
    cam.configure(cam.create_preview_configuration(
        main={"size": (FRAME_W, FRAME_H), "format": "RGB888"},
        sensor={"output_size": (2304, 1296), "bit_depth": 10}))
    cam.start()
    time.sleep(1.0)
    # Letterbox (scale + grey bars) as in training; stretching 4:3 to square causes misreads.
    scale = min(net_w / FRAME_W, net_h / FRAME_H)
    new_w, new_h = round(FRAME_W * scale), round(FRAME_H * scale)
    left, top = (net_w - new_w) // 2, (net_h - new_h) // 2
    try:
        while True:
            # Picamera2 "RGB888" is BGR byte order; YOLO wants RGB, so swap.
            rgb = cv2.cvtColor(cam.capture_array(), cv2.COLOR_BGR2RGB)
            boxed = cv2.copyMakeBorder(cv2.resize(rgb, (new_w, new_h)), top, net_h - new_h - top,
                                       left, net_w - new_w - left, cv2.BORDER_CONSTANT, value=(114, 114, 114))
            blob = boxed.astype(np.float32) / 255.0
            blob = np.expand_dims(blob.transpose(2, 0, 1), 0)
            preds = np.squeeze(session.run(None, {inp.name: blob})[0], 0).T  # [N, 4+classes]
            conf = preds[:, 4:].max(axis=1)
            keep = conf >= CONF_THRESHOLD
            boxes, confs, ids = preds[keep, :4], conf[keep], preds[keep, 4:].argmax(axis=1)
            rects = [[int(cx - w / 2), int(cy - h / 2), int(w), int(h)] for cx, cy, w, h in boxes]
            idx = cv2.dnn.NMSBoxes(rects, confs.tolist(), CONF_THRESHOLD, IOU_THRESHOLD)
            yield [(classes[int(ids[i])], (float(boxes[i][0]) - left) / scale, (float(boxes[i][1]) - top) / scale, float(confs[i]))
                   for i in np.array(idx).flatten()]
    finally:
        cam.stop()


def run_camera(link, split):
    tracker = Tracker(split * FRAME_H)
    print("Camera live. 'r'+Enter = reshuffle, 'n'+Enter = table cleared (new round), 'q'+Enter = quit.")
    first = True
    for dets in detections():
        if link.poll():
            tracker.tracks = []
            print("shoe reset by PSoC")
        for label, owner, y in tracker.update(merge(dets)):
            print(f"(saw {label} at y={y:.0f}/{FRAME_H}, split={tracker.split_y:.0f})")
            if link.card(label, owner) is False:  # None = no reply: not retried, it may have arrived
                tracker.unsend(label, y)
        if first:  # cards already on the table at startup were counted by the previous run
            first = False
            tracker.adopt()
            if tracker.tracks:
                print(f"{len(tracker.tracks)} card(s) already on table: assumed counted")
        if select.select([sys.stdin], [], [], 0)[0]:
            cmd = sys.stdin.readline().strip()
            if cmd == "r":
                link.reset()
                tracker.tracks = []
            elif cmd == "n":
                tracker.tracks = []
            elif cmd == "q":
                return


# Scripted hand: player, dealer up, player, dealer flips hole card, dealer draw.
# The engine may reject later cards depending on what the bot decided; that's a useful test too.
FAKE_HAND = [("10S", "P"), ("6H", "D"), ("7C", "P"), ("KD", "D"), ("5H", "D")]


def run_fake(link):
    link.reset()
    input("Type 'bj new' in the PSoC console, then press Enter here...")
    for label, owner in FAKE_HAND:
        time.sleep(1)
        link.card(label, owner)


# ---------------------------------------------------------------- self-check
def selftest():
    # merge: two corners of one card -> one; same label far apart -> two
    assert len(merge([("7S", 100, 100, .9), ("7S", 185, 210, .8)])) == 1
    assert len(merge([("7S", 100, 100, .9), ("7S", 700, 100, .8)])) == 2

    # tracker: confirmed once after CONFIRM frames, owner by y, re-emits after leaving
    t = Tracker(split_y=240)
    out = []
    for _ in range(8):
        out += t.update([("7S", 100, 100)])
    assert [o[:2] for o in out] == [("7S", "D")], out
    for _ in range(MISS_MAX + 2):
        t.update([])
    out = []
    for _ in range(CONFIRM):
        out += t.update([("7S", 100, 400)])
    assert [o[:2] for o in out] == [("7S", "P")], out
    t = Tracker(240)  # center jumps when only one corner is visible: still one card
    out = []
    for i in range(12):
        out += t.update([("6H", 200, 300) if i % 2 else ("6H", 285, 410)])
    assert len(out) == 1, out
    # splitting a pair: sliding a counted card elsewhere must not count it again
    t = Tracker(240)
    pair = [("8S", 260, 360), ("8H", 460, 360)]
    out = [e for _ in range(CONFIRM) for e in t.update(pair)]
    out += [e for _ in range(3) for e in t.update([])]
    out += [e for _ in range(CONFIRM + 2) for e in t.update([("8S", 40, 360), ("8H", 600, 360)])]
    assert len(out) == 2, out

    t = Tracker(240)  # flicker never confirms
    assert not any(t.update([("2C", 1, 1)] if i % 2 else []) for i in range(30))

    # rejected card is offered again, but only MAX_TRIES times; adopt() skips cards present at start
    t = Tracker(240)
    for _ in range(CONFIRM):
        out = t.update([("9H", 1, 100)])
    for _ in range(MAX_TRIES - 1):
        t.unsend("9H", 100)
        out = [e for _ in range(CONFIRM) for e in t.update([("9H", 1, 100)])]
        assert len(out) == 1, out
    t.unsend("9H", 100)
    assert not any(t.update([("9H", 1, 100)]) for _ in range(CONFIRM + 2))
    t = Tracker(240)
    t.update([("9H", 1, 100)])
    t.adopt()
    assert not any(t.update([("9H", 1, 100)]) for _ in range(CONFIRM + 2))

    # label flip on a still, already-sent card is not a new card
    t = Tracker(240)
    out = [e for _ in range(4) for e in t.update([("KS", 100, 100)])]
    for _ in range(CONFIRM + 2):
        out += t.update([("4S", 110, 105)])
    out += [e for _ in range(4) for e in t.update([("KS", 100, 100)])]
    assert [o[:2] for o in out] == [("KS", "D")], out
    # unsent flip-flop between two labels: the majority label is sent, once
    t = Tracker(240)
    out = []
    for lab in ["KS", "KS", "KS", "4S", "KS", "KS", "KS", "KS"]:
        out += t.update([(lab, 100, 100)])
    assert [o[:2] for o in out] == [("KS", "D")], out

    # one card, corners read as two suits (together or later): sent once
    for first in ([("JD", 100, 300), ("JH", 185, 410)], [("JD", 100, 300)]):
        t = Tracker(240)
        out = [e for _ in range(CONFIRM) for e in t.update(first)]
        out += [e for _ in range(CONFIRM + 2) for e in t.update([("JD", 100, 300), ("JH", 185, 410)])]
        assert [o[:2] for o in out] == [("JD", "P")], out
    # same rank on the other side of the table, or well apart, is a second card
    t = Tracker(240)
    out = [e for _ in range(CONFIRM) for e in t.update([("6S", 100, 300), ("6H", 100, 180), ("6C", 400, 300)])]
    assert len(out) == 3, out

    # identical cards a card-width gap apart are two cards
    assert len(merge([("9S", 158, 65, .9), ("9S", 242, 175, .9), ("9S", 368, 65, .8), ("9S", 452, 175, .8)])) == 2
    # up card's corner misread while the card stays visible: ignored; hole card beside it: sent
    t = Tracker(240)
    up = [("9S", 158, 65, .9), ("9S", 242, 175, .9)]
    for _ in range(CONFIRM):
        t.update(merge(up))
    bad = [up[0], ("6S", 245, 172, .9), ("4H", 320, 120, .9)]
    out = [e for _ in range(40) for e in t.update(merge(bad))]
    assert [o[0] for o in out] == ["4H"], out

    # link: ok / err / unprompted "shuffled" against a tiny PSoC stand-in
    class Fake:
        def __init__(self): self.q = []
        @property
        def in_waiting(self): return len(self.q)
        def readline(self): return self.q.pop(0) if self.q else b""
        def write(self, b):
            w = b.decode().split()
            r = "ok 0" if w[0] == "reset" else "err bad card line" if w[1] == "XX" else f"ok {w[3]}"
            self.q.append((r + "\n").encode())
    ser = Fake()
    link = Link(ser)
    link.reset()
    assert link.card("10S", "P") is True
    assert link.card("XX", "D") is False
    assert not link.poll()
    ser.q.append(b"shuffled\n")
    assert link.poll() and not link.poll()
    ser.q.append(b"shuffled\n")  # one still unread when a card goes out is not lost
    assert link.card("6H", "D") and link.poll()
    print("selftest ok")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default="/dev/ttyAMA0")
    ap.add_argument("--split", type=float, default=DEALER_FRAC, help="dealer/player boundary, fraction of frame height")
    ap.add_argument("--fake", action="store_true")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        selftest()
        sys.exit()
    import serial  # pip install pyserial
    link = Link(serial.Serial(a.port, BAUD, timeout=0.1))
    try:
        run_fake(link) if a.fake else run_camera(link, a.split)
    except KeyboardInterrupt:
        print("\nDone.")
