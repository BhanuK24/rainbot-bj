import cv2
import time
import ast
import numpy as np
import onnxruntime as ort
from picamera2 import Picamera2
import serial  # pip install pyserial

# 1. Initialize ONNX model
model_path = "models/playing_cards.onnx"
session_opts = ort.SessionOptions()
session_opts.intra_op_num_threads = 4
session_opts.execution_mode = ort.ExecutionMode.ORT_SEQUENTIAL
session_opts.graph_optimization_level = ort.GraphOptimizationLevel.ORT_ENABLE_ALL

session = ort.InferenceSession(model_path, session_opts, providers=['CPUExecutionProvider'])
input_name = session.get_inputs()[0].name
_, _, net_h, net_w = session.get_inputs()[0].shape

# Extract label dictionary directly from model metadata if present
meta = session.get_modelmeta().custom_metadata_map
if 'names' in meta:
    CLASSES = ast.literal_eval(meta['names'])
else:
    CLASSES = {
        0: '10C', 1: '10D', 2: '10H', 3: '10S', 4: '2C', 5: '2D', 6: '2H', 7: '2S',
        8: '3C', 9: '3D', 10: '3H', 11: '3S', 12: '4C', 13: '4D', 14: '4H', 15: '4S',
        16: '5C', 17: '5D', 18: '5H', 19: '5S', 20: '6C', 21: '6D', 22: '6H', 23: '6S',
        24: '7C', 25: '7D', 26: '7H', 27: '7S', 28: '8C', 29: '8D', 30: '8H', 31: '8S',
        32: '9C', 33: '9D', 34: '9H', 35: '9S', 36: 'AC', 37: 'AD', 38: 'AH', 39: 'AS',
        40: 'JC', 41: 'JD', 42: 'JH', 43: 'JS', 44: 'KC', 45: 'KD', 46: 'KH', 47: 'KS',
        48: 'QC', 49: 'QD', 50: 'QH', 51: 'QS'
    }

# 2. Configure Pi Camera Module 3
picam2 = Picamera2()
config = picam2.create_preview_configuration(main={"size": (640, 480), "format": "RGB888"})
picam2.configure(config)
picam2.start()
time.sleep(1.0)

print(f"Rainbot Card Engine Active: Model input {net_w}x{net_h}")
print("Point camera at playing cards. Press Ctrl+C to terminate.\n")

CONF_THRESHOLD = 0.50
IOU_THRESHOLD = 0.45
last_print = 0

# UART to the PSoC (needs DEMO_PI_ECHO firmware). Demo still runs if it's missing.
try:
    uart = serial.Serial("/dev/ttyAMA0", 115200, timeout=0.1)
except serial.SerialException as e:
    uart = None
    print(f"UART unavailable ({e}); printing locally only")

try:
    while True:
        t0 = time.time()
        
        # 1. Capture RGB frame from camera
        frame_rgb = picam2.capture_array()

        # 2. Convert to BGR (required by the model weights)
        frame_bgr = cv2.cvtColor(frame_rgb, cv2.COLOR_RGB2BGR)

        # 3. Resize and normalize to [0.0, 1.0]
        blob = cv2.resize(frame_bgr, (net_w, net_h))
        blob = blob.astype(np.float32) / 255.0
        blob = blob.transpose(2, 0, 1)  # HWC to CHW
        blob = np.expand_dims(blob, axis=0)

        # 4. Single-pass ONNX Inference
        outputs = session.run(None, {input_name: blob})[0]
        preds = np.squeeze(outputs, axis=0).T  # [8400, 56]

        # 5. Extract bounding boxes and class probabilities
        scores = preds[:, 4:]
        max_scores = np.max(scores, axis=1)
        best_classes = np.argmax(scores, axis=1)

        mask = max_scores >= CONF_THRESHOLD
        valid_boxes = preds[mask, :4]
        valid_scores = max_scores[mask]
        valid_classes = best_classes[mask]

        boxes = []
        confidences = []
        class_ids = []

        for i in range(len(valid_scores)):
            cx, cy, w, h = valid_boxes[i]
            x = int(cx - w / 2)
            y = int(cy - h / 2)
            boxes.append([x, y, int(w), int(h)])
            confidences.append(float(valid_scores[i]))
            class_ids.append(int(valid_classes[i]))

        # Non-Maximum Suppression
        indices = cv2.dnn.NMSBoxes(boxes, confidences, CONF_THRESHOLD, IOU_THRESHOLD)

        detected_cards = []
        if len(indices) > 0:
            for idx in indices.flatten():
                cid = class_ids[idx]
                label = CLASSES.get(cid, str(cid))
                detected_cards.append(f"{label} ({confidences[idx]*100:.0f}%)")

        latency = (time.time() - t0) * 1000
        now = time.time()

        if detected_cards and (now - last_print > 0.3):
            timestamp = time.strftime("%H:%M:%S")
            line = f"[{timestamp}] Latency: {latency:.1f}ms | Cards: {', '.join(detected_cards)}"
            print(line)
            if uart:
                uart.write((line + "\n").encode())
            last_print = now

        time.sleep(0.01)

except KeyboardInterrupt:
    print("\nStopping camera...")
    picam2.stop()
    print("Done.")
