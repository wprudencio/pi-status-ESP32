# pi-status-ESP32

https://github.com/user-attachments/assets/f38ef0bb-0c09-4cff-a733-215079dffa45

```
pi agent  →  status-notifier.ts (extension)  →  HTTP webhook  →  ESP32 (pistatus sketch)
```

---

## Overview

| Component | Language | Role |
|---|---|---|
| `status-notifier.ts` | TypeScript | pi extension — listens to all agent events and POSTs them to a webhook URL |
| `pistatus/` | C++ (Arduino) | ESP32 sketch — receives the HTTP requests and acts on them |

---

## Repository Structure

```
PiStatus-ESP32/
├── status-notifier.ts      # pi extension
└── pistatus/               # Arduino sketch for the ESP32
    └── pistatus.ino
```

---

## How It Works

1. **`status-notifier.ts`** registers listeners for every known pi event (`session_start`, `agent_start`, `tool_call`, `turn_end`, etc.).
2. On each event it POSTs a JSON payload to `http://<ESP32_IP>/status?event=<eventName>`.
3. The **ESP32 sketch** (`pistatus`) runs a small HTTP server, parses the incoming request, and can trigger any hardware output you wire up.

---

## Prerequisites

- Node.js / Deno environment with [pi coding agent](https://github.com/mariozechner/pi-coding-agent) installed
- An ESP32 board (any variant with Wi-Fi)
- Arduino IDE **or** PlatformIO
- Both the ESP32 and the host machine on the **same local network**

---

## Installation

### 1 — ESP32 Sketch

1. Open `pistatus/pistatus.ino` in the Arduino IDE (or PlatformIO).
2. Set your Wi-Fi credentials inside the sketch:
   ```cpp
   const char* ssid     = "YOUR_SSID";
   const char* password = "YOUR_PASSWORD";
   ```
3. Flash the sketch to your ESP32.
4. Open the Serial Monitor and note the IP address assigned to the board (e.g. `192.168.0.235`).

### 2 — pi Extension

Copy `status-notifier.ts` to one of pi's auto-discovered extension directories:

```bash
# Global (applies to all projects)
cp status-notifier.ts ~/.pi/agent/extensions/status-notifier.ts

# Project-only
cp status-notifier.ts .pi/extensions/status-notifier.ts
```

---

## Configuration

The extension is configured via the constants at the top of `status-notifier.ts`:

| Variable | Where to set | Description |
|---|---|---|
| `WEBHOOK_URL` | Hardcoded in the file | Base URL of the ESP32 endpoint. Change to match your board's IP. Default: `http://192.168.0.235/status?event=` |
| `PI_STATUS_SECRET` | Environment variable | Optional shared secret — sent as the `X-Pi-Secret` header for basic auth |

Example — setting a secret before launching pi:

```bash
export PI_STATUS_SECRET=mysecret
pi ...
```

---

## Webhook Request Format

Each event triggers a `POST` request to:

```
POST http://<ESP32_IP>/status?event=<eventName>
Content-Type: application/json
X-Pi-Secret: <secret>   (if PI_STATUS_SECRET is set)

<raw event payload as JSON>
```

---


## Troubleshooting

| Problem | Fix |
|---|---|
| ESP32 not reachable | Confirm both devices are on the same subnet; check the IP in `WEBHOOK_URL` |
| `[status-notifier] HTTP 4xx` in pi logs | Verify the sketch is running and the URL path matches |
| Events not firing | Make sure the extension file is in a directory pi scans at startup |
| Secret mismatch | Ensure `PI_STATUS_SECRET` matches what the sketch validates (if implemented) |

## License
 
This project is licensed under the [MIT License](LICENSE).
---

## License

No license is specified in this repository. All rights reserved by the author unless otherwise stated.
