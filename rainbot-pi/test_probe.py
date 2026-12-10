import cv2
import time
import numpy as np
import onnxruntime as ort
from picamera2 import Picamera2

session_opts = ort.SessionOptions()
session_opts.intra_op_num_threads = 4
session = ort.InferenceSession("models/playing_cards.onnx", session_opts, providers=['CPUExecutionProvider'])

input_name = session.get_inputs()[0].name
_, _, net_h, net_w = session.get_inputs()[0].shape

picam2 = Picamera2()
config = picam2.create_preview_configuration(main={"size": (640, 480), "format": "RGB888"})
picam2.configure(config)
picam2.start()
time.sleep(1.0)

print(f"Monitoring live frame scores... Input: {net_w}x{net_h}")

last_stat = time.time()

try:
    while True:
        frame = picam2.capture_array()  # RGB frame

        # Prepare blob
        blob = cv2.resize(frame, (net_w, net_h))
        blob = blob.astype(np.float32) / 255.0
        blob = blob.transpose(2, 0, 1)
        blob = np.expand_dims(blob, axis=0)

        t0 = time.time()
        outputs = session.run(None, {input_name: blob})[0]
        dt = (time.time() - t0) * 1000

        preds = np.squeeze(outputs, axis=0).T  # [8400, 56]
        scores = preds[:, 4:]                  # class scores
        max_score = float(np.max(scores))
        best_class = int(np.argmax(np.max(scores, axis=0)))

        # Also check BGR in case model was trained on BGR
        blob_bgr = cv2.cvtColor(cv2.resize(frame, (net_w, net_h)), cv2.COLOR_RGB2BGR)
        blob_bgr = blob_bgr.astype(np.float32) / 255.0
        blob_bgr = blob_bgr.transpose(2, 0, 1)
        blob_bgr = np.expand_dims(blob_bgr, axis=0)
        outputs_bgr = session.run(None, {input_name: blob_bgr})[0]
        preds_bgr = np.squeeze(outputs_bgr, axis=0).T
        max_score_bgr = float(np.max(preds_bgr[:, 4:]))

        if time.time() - last_stat > 1.0:
            print(f"[{time.strftime('%H:%M:%S')}] Latency: {dt:.1f}ms | Max Score (RGB): {max_score:.3f} | Max Score (BGR): {max_score_bgr:.3f}")
            last_stat = time.time()

        time.sleep(0.02)

except KeyboardInterrupt:
    picam2.stop()
