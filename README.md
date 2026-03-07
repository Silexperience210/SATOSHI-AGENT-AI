# SATOSHI AGENT AI

> Bitcoin & Lightning voice assistant on ESP32-S3 — Powered by Claude AI

[![Web Flasher](https://img.shields.io/badge/Flash-Web%20Flasher-orange)](https://silexperience210.github.io/SATOSHI-AGENT-AI/)
[![License](https://img.shields.io/badge/License-CeCILL-blue)](LICENSE)
[![Platform](https://img.shields.io/badge/Platform-ESP32--S3-green)](https://www.freenove.com/product/fnk0085/)

---

## What is it?

SATOSHI is a Bitcoin voice assistant running entirely on an ESP32-S3. It wakes up on the word "SATOSHI", understands natural language, answers questions about Bitcoin in real time, manages a Lightning wallet, trades on LN Markets, swaps via Boltz, posts on Nostr, and can even host its own local Nostr relay.

**Everything runs on the microcontroller** — no server, no cloud except Bitcoin/Claude/TTS APIs.

---

## Features

### Voice & Intelligence
- **Wake word "SATOSHI"** — hands-free activation via I2S microphone
- **Claude AI (Anthropic)** — intelligent conversations with real-time Bitcoin context
- **SSE Streaming** — first sentence spoken in < 1s (TTS triggered sentence by sentence)
- **Multi-provider TTS** — Groq, Google TTS, or OpenAI TTS
- **Whisper STT** — voice transcription via Groq Whisper API
- **Semantic memory** — Claude extracts and remembers persistent facts about you (SPIFFS `/satoshi_facts.json`)

### Bitcoin & Lightning
- **Real-time BTC price** — via mempool.space (price, % change, block height)
- **Fear & Greed Index** — market sentiment updated hourly (api.alternative.me)
- **Network fees** — eco / mid / fast in sat/vB
- **Holographic dashboard** — 60min sparkline, color-coded fee bars, next block countdown, network hashrate
- **Lightning wallet via NWC** — pay and receive via Nostr Wallet Connect (NIP-47)
- **Braiins / Bitaxe** — mining pool and local miner monitoring

### Swaps & Trading
- **Boltz Exchange** — vocal Lightning ↔ on-chain swaps (reverse + submarine)
- **LN Markets** — full vocal futures trading (long/short, open/close/list, deposit/withdraw)
- **LNURL-auth** — automatic authentication via your Nostr key, no token to configure

### Nostr
- **Vocal Nostr client** — "post on Nostr: Bitcoin at 100k" → kind:1 note published (NIP-01)
- **Read mentions** — "read my mentions" → displays latest mentions
- **Vocal zap** — "zap 21 sats to Alice" (NIP-57, via NWC)
- **Embedded Nostr relay** — `ws://IP:8080`, voice-activated, full NIP-01 (SPIFFS storage, 200 events max)
- **Auto-generated Nostr key** — generated on first boot, saved to NVS. Same key used for LNURL-auth on LN Markets.

### Display & LED
- **Animated ₿ face** — Bitcoin eyes (circle + ₿ logo), lip-sync during speech (audio RMS amplitude)
- **BTC Dashboard** — swipe left/right navigation (Ready ↔ Dashboard ↔ ₿ Face)
- **WS2812 LED** — state indicator:
  - Idle: soft blue breathing
  - Listening: green pulse
  - AI processing: **strong orange breathing (40→255, 600ms)**
  - Speaking: orange with audio amplitude
  - Relay active: **fixed violet**
  - Error: red

---

## Hardware

| Component | Details |
|---|---|
| **Microcontroller** | ESP32-S3 (Freenove FNK0085 with built-in 2.8" screen) |
| **Display** | ILI9341V — 320×240 px, landscape, capacitive touch |
| **LED** | WS2812 RGB on GPIO42 |
| **Microphone** | I2S (built-in or external) |
| **Speaker** | 8Ω / 3W (I2S amp) |
| **Power** | 5V USB or LiPo battery |

Buy: [Freenove ESP32-S3 2.8" Touchscreen (FNK0085)](https://www.freenove.com/product/fnk0085/)

---

## Flash the firmware

### Option 1 — Web Flasher (recommended, no install required)

1. Open [**https://silexperience210.github.io/SATOSHI-AGENT-AI/**](https://silexperience210.github.io/SATOSHI-AGENT-AI/) in Chrome
2. Connect your ESP32-S3 via USB
3. Click "Connect" and follow the instructions

> Requires a Chromium-based browser (Chrome, Edge, Brave) — Web Serial API

### Option 2 — esptool (command line)

```bash
pip install esptool
esptool.py --chip esp32s3 --port COMx write_flash \
  0x0     firmware/bootloader.bin \
  0x8000  firmware/partitions.bin \
  0xe000  firmware/boot_app0.bin \
  0x10000 firmware/firmware.bin
```

### Option 3 — Build from source

```bash
git clone https://github.com/Silexperience210/SATOSHI-AGENT-AI.git
cd SATOSHI-AGENT-AI
pio run --target upload
```

---

## Configuration

On first boot, SATOSHI creates a WiFi access point **SATOSHI-Setup**.

1. Connect to that network
2. Open `http://192.168.4.1` in a browser
3. Fill in the fields:

| Field | Description |
|---|---|
| WiFi SSID / Password | Your home WiFi network |
| **Anthropic API Key** | [console.anthropic.com](https://console.anthropic.com) |
| Groq API Key | Fast TTS/STT (free tier) — [console.groq.com](https://console.groq.com) |
| **NWC String** | `nostr+walletconnect://...` — Lightning wallet via Nostr Wallet Connect |
| Braiins Token | Optional — mining pool monitoring |
| Bitaxe IP | Optional — local miner monitoring |
| **Nostr Private Key** | Hex 32 bytes — auto-generated if empty |
| **Nostr Relay URL** | Default: `wss://relay.damus.io` |

> **No LNbits needed.** NWC handles everything: pay, receive, balance. Your Nostr key also serves as your LNURL-auth identity on LN Markets — no separate token required.

---

## Touch navigation

| Touch zone | Action |
|---|---|
| Left edge (x < 80) | Show BTC Dashboard |
| Center (x 80–240) | Start voice interaction |
| Right edge (x > 240) | Show animated ₿ face in idle |

Three indicator dots at the bottom of the screen: `● ○ ○` Ready / `○ ● ○` Dashboard / `○ ○ ●` Face

---

## Voice commands

| Command | Action |
|---|---|
| "What is the Bitcoin price?" | Price, change, network stats |
| "Send 100 sats to bob@wallet.com" | Lightning payment via NWC |
| "I want to receive 500 sats" | Generates a BOLT11 QR code |
| "My wallet stats" | Balance and history |
| "Mining status" | Bitaxe / Braiins hashrate, power, temp |
| "Post on Nostr: [message]" | Publishes a kind:1 note |
| "Read my mentions" | Displays latest Nostr mentions |
| "Zap 21 sats to npub1..." | Lightning zap via Nostr |
| "Activate the relay" | Starts local Nostr relay (ws://IP:8080) |
| "Swap 50000 sats to bc1q..." | Boltz reverse swap (Lightning → on-chain) |
| "Swap 50000 sats from on-chain" | Boltz submarine swap (on-chain → Lightning) |
| "Connect to LN Markets" | LNURL-auth via Nostr key, no token needed |
| "Long 50 dollars BTC leverage 10" | Opens a futures position |
| "Short 100 dollars BTC leverage 5" | Opens a short position |
| "Close all positions" | Closes all open futures |
| "My LN Markets positions" | Lists open trades with P&L |
| "Deposit 10000 sats on LN Markets" | Pays deposit invoice via NWC automatically |
| "Withdraw 5000 sats from LN Markets" | LNURL-withdraw |

---

## Architecture

```
src/
├── main.cpp                 — State machine, main loop, action dispatcher
├── config.h/.cpp            — NVS configuration (Preferences)
├── captive_portal.cpp       — WiFi setup + web portal
│
├── claude_api.h/.cpp        — Claude API (SSE streaming, Bitcoin system prompt)
├── tts_google.cpp           — Text-to-Speech (Groq/Google/OpenAI)
├── keyboard.h/.cpp          — Wake word + I2S microphone
│
├── bitcoin_api.h/.cpp       — mempool.space (price, fees, blocks, hashrate)
├── fear_greed.h/.cpp        — Fear & Greed Index (api.alternative.me)
├── price_history.h/.cpp     — 60-point ring buffer sparkline (SPIFFS)
├── mining_manager.cpp       — Braiins + Bitaxe monitoring
│
├── nwc_api.h/.cpp           — Nostr Wallet Connect NIP-47 (Lightning payments)
├── nostr_client.h/.cpp      — Vocal Nostr client (post/read/zap, NIP-01)
├── nostr_relay.h/.cpp       — Embedded Nostr relay (ws://IP:8080, NIP-01)
├── schnorr.h/.cpp           — Schnorr BIP-340 (mbedtls + micro-ecc secp256k1)
│
├── lnurl_auth.h/.cpp        — LNURL-auth LUD-04 (secp256k1 auto-auth, no token)
├── boltz_api.h/.cpp         — Boltz Exchange v2 (Lightning ↔ on-chain swaps)
├── lnmarkets_api.h/.cpp     — LN Markets API v2 (full futures trading)
│
├── display.h/.cpp           — ILI9341V: animated ₿ face + holographic dashboard
├── rgb_led.h/.cpp           — WS2812 GPIO42 (states + animations)
├── touch.h/.cpp             — Capacitive touch (swipe detection)
│
└── semantic_memory.h/.cpp   — Semantic memory (facts extracted by Claude)
```

---

## Libraries

- `arduino-libraries/Arduino_GFX` — ILI9341V display driver
- `bblanchon/ArduinoJson` — JSON parsing
- `links2004/WebSockets` — WebSocketsServer (Nostr relay)
- `mbedTLS` — SHA256, HMAC, crypto (via ESP-IDF)
- `micro-ecc` — secp256k1 ECDH + ECDSA + public key derivation
- `ESP32 Arduino framework` — WiFiClientSecure, SPIFFS, I2S, esp_random

---

## License

CeCILL License — see [LICENSE](LICENSE)

---

## Disclaimer

Experimental and educational project. Bitcoin/Lightning/Nostr private keys are stored in ESP32 flash. Do not use with significant amounts. Use at your own risk.
