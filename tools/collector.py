
import serial
import pandas as pd
from datetime import datetime
import time
import os

PORT = "COM7"
BAUD_RATE = 115200
TARGET_READINGS = 20

print("TELEGUARDIAN DATA COLLECTOR")

session_id = input("Enter Session ID (e.g. S01): ").strip().upper()
spot = input("Enter Room/Spot name: ").strip().lower()
fault_label = input(
    "Enter Fault Label (none/congestion/weak_signal): "
).strip().lower()

if fault_label not in ["none", "congestion", "weak_signal"]:
    raise ValueError("Invalid fault label.")

if not session_id or not spot:
    raise ValueError("Session ID and spot cannot be empty.")

filename = f"teleguardian_{session_id}_{spot}_{fault_label}.csv"

columns = [
    "timestamp", "session_id", "spot",
    "rssi", "rssi_variance", "latency_ms",
    "packet_loss_pct", "throughput_mbps",
    "x", "y", "fault_label"
]

readings = []
room_sent = False
experiment_sent = False
csv_started = False
batch_finished = False

print("\nConnecting to ESP32...")

try:
    esp32 = serial.Serial(PORT, BAUD_RATE, timeout=1)
    time.sleep(2)

    print("Connected. Waiting for ESP32 prompts...\n")

    while True:
        line = esp32.readline().decode(
            "utf-8", errors="ignore"
        ).strip()

        if not line:
            continue

        print(line)

        # Automatically send room name
        if "Enter room/spot name" in line and not room_sent:
            esp32.write((spot + "\n").encode())
            room_sent = True
            print("Python sent room name:", spot)
            continue

        # Start a labelled experiment
        if "Is this a labelled experiment?" in line and not experiment_sent:
            esp32.write(b"yes\n")
            experiment_sent = True
            print("Python sent: YES")
            continue

        # Start collecting only after CSV header
        if "spot,rssi,rssi_variance,latency_ms" in line:
            csv_started = True
            continue

        # Read CSV measurement rows
        if csv_started and len(readings) < TARGET_READINGS:
            values = line.split(",")

            if len(values) == 6:
                try:
                    row_spot, rssi, variance, latency, loss, throughput = values

                    float(rssi)
                    float(variance)
                    float(loss)

                    row = {
                        "timestamp": datetime.now().astimezone().isoformat(timespec="seconds"),
                        "session_id": session_id,
                        "spot": spot,
                        "rssi": float(rssi),
                        "rssi_variance": float(variance),
                        "latency_ms": float(latency) if latency.strip() else None,
                        "packet_loss_pct": float(loss),
                        "throughput_mbps": float(throughput) if throughput.strip() else None,
                        "x": None,
                        "y": None,
                        "fault_label": fault_label
                    }

                    readings.append(row)
                    print(f"Captured {len(readings)}/{TARGET_READINGS}")

                except ValueError:
                    pass

        # Wait until ESP32 completes its batch
        if "BATCH SUMMARY" in line:
            batch_finished = True

        # Finish this session
        if "Done with analysis?" in line and batch_finished:
            esp32.write(b"yes\n")
            print("Python sent: YES (finish)")
            break

except KeyboardInterrupt:
    print("\nStopped by user.")

except serial.SerialException as error:
    print("Serial error:", error)

finally:
    if "esp32" in locals() and esp32.is_open:
        esp32.close()

    if readings:
        df = pd.DataFrame(readings, columns=columns)
        df.to_csv(filename, index=False)

        print("\nCSV SAVED SUCCESSFULLY")
        print("Readings saved:", len(df))
        print("File:", os.path.abspath(filename))

        if len(df) < TARGET_READINGS:
            print("WARNING: Fewer than 20 valid readings received.")
    else:
        print("\nNo readings saved.")
