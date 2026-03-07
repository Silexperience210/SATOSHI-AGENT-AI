# SATOSHI AGENT AI

> Assistant vocal Bitcoin & Lightning sur ESP32-S3 — Powered by Claude AI

[![Web Flasher](https://img.shields.io/badge/Flash-Web%20Flasher-orange)](https://silexperience210.github.io/SATOSHI-AGENT-AI/)
[![License](https://img.shields.io/badge/License-CeCILL-blue)](LICENSE)
[![Platform](https://img.shields.io/badge/Platform-ESP32--S3-green)](https://www.freenove.com/product/fnk0085/)

---

## Présentation

SATOSHI est un assistant vocal Bitcoin embarqué sur ESP32-S3. Il répond à la voix ("SATOSHI"), consulte les données Bitcoin en temps réel, gère un wallet Lightning, poste sur Nostr, et peut même héberger son propre relay Nostr local.

**Tout tourne sur le microcontrôleur** — pas de serveur, pas de cloud autre que les APIs Bitcoin/Claude/TTS.

---

## Features

### Intelligence & Voix
- **Wake word "SATOSHI"** — activation vocale mains-libres (I2S microphone)
- **Claude AI (Anthropic)** — conversations intelligentes avec contexte Bitcoin temps réel
- **Streaming SSE** — latence < 1s sur la première phrase (TTS déclenché phrase par phrase)
- **TTS multi-providers** — Groq, Google TTS, ou OpenAI TTS
- **STT Whisper** — transcription vocale via Groq Whisper API
- **Mémoire sémantique** — Claude extrait et mémorise des faits durables sur l'utilisateur (SPIFFS `/satoshi_facts.json`)

### Bitcoin & Lightning
- **Prix BTC temps réel** — via mempool.space (prix, variation %, hauteur de bloc)
- **Fear & Greed Index** — sentiment marché mis à jour toutes les heures (api.alternative.me)
- **Frais réseau** — eco / mid / fast en sat/vB
- **Dashboard holographique** — sparkline 60min, barre de fees colorée, countdown prochain bloc, hashrate réseau
- **Wallet Lightning NWC** — paiements et réceptions via Nostr Wallet Connect (NIP-47)
- **LNbits** — intégration directe LNbits wallet
- **Braiins / Bitaxe** — monitoring mining pool et mineurs locaux

### Nostr
- **Client Nostr vocal** — "poste sur Nostr : Bitcoin à 100k" → note publiée (NIP-01)
- **Lecture des mentions** — "lis mes mentions" → affiche les dernières mentions
- **Zap vocal** — "zappe 21 sats à Alice" (NIP-57, via NWC)
- **Relay Nostr embarqué** — `ws://IP:8080`, activation vocale, NIP-01 complet (stockage SPIFFS, 200 events max)
- **Clé Nostr auto-générée** — générée au premier démarrage, sauvegardée en NVS

### Affichage & LED
- **Face ₿ animée** — yeux Bitcoin (cercle + logo ₿), lip-sync pendant la parole (amplitude RMS audio)
- **Dashboard BTC** — navigation swipe gauche/droite (Ready ↔ Dashboard ↔ Face ₿)
- **LED WS2812** — comportement par état :
  - Idle : respiration bleue douce
  - Écoute : vert pulsant
  - Traitement Claude : **orange fort respirant (40→255, 600ms)** ← nouveau
  - Parole : orange avec amplitude audio
  - Relay actif : **violet fixe** ← nouveau
  - Erreur : rouge

---

## Hardware

| Composant | Détails |
|---|---|
| **Microcontrôleur** | ESP32-S3 (Freenove FNK0085 avec écran 2.8" intégré) |
| **Écran** | ILI9341V — 320×240 px, landscape, capacitive touch |
| **LED** | WS2812 RGB sur GPIO42 |
| **Microphone** | I2S (intégré ou externe) |
| **Haut-parleur** | 8Ω / 3W (I2S ampli) |
| **Alimentation** | 5V USB ou batterie LiPo |

Achat : [Freenove ESP32-S3 2.8" Touchscreen (FNK0085)](https://www.freenove.com/product/fnk0085/)

---

## Flasher le firmware

### Option 1 — Web Flasher (recommandé, sans installation)

1. Ouvrir [**https://silexperience210.github.io/SATOSHI-AGENT-AI/**](https://silexperience210.github.io/SATOSHI-AGENT-AI/) dans Chrome
2. Connecter l'ESP32-S3 en USB
3. Cliquer "Connect" et suivre les instructions

> Requiert un navigateur Chromium (Chrome, Edge, Brave) — Web Serial API

### Option 2 — esptool (ligne de commande)

```bash
pip install esptool
esptool.py --chip esp32s3 --port COMx write_flash \
  0x0     firmware/bootloader.bin \
  0x8000  firmware/partitions.bin \
  0xe000  firmware/boot_app0.bin \
  0x10000 firmware/firmware.bin
```

### Option 3 — Build depuis les sources

```bash
git clone https://github.com/Silexperience210/SATOSHI-AGENT-AI.git
cd SATOSHI-AGENT-AI
pio run --target upload
```

---

## Configuration

Au premier démarrage, SATOSHI crée un point d'accès WiFi **SATOSHI-AGENT-AI**.

1. Se connecter à ce réseau
2. Ouvrir `http://192.168.4.1` dans un navigateur
3. Remplir les champs :

| Champ | Description |
|---|---|
| WiFi SSID / Password | Réseau WiFi domicile |
| **Anthropic API Key** | [console.anthropic.com](https://console.anthropic.com) |
| Groq API Key | TTS/STT rapide (gratuit) — [console.groq.com](https://console.groq.com) |
| NWC String | `nostr+walletconnect://...` — wallet Lightning via NWC |
| LNbits URL + Key | Optionnel, pour LNbits wallet |
| Braiins Token | Optionnel, pour mining pool |
| Bitaxe IP | Optionnel, monitoring mineur local |
| **Nostr Private Key** | Hex 32 bytes — auto-généré si vide |
| **Nostr Relay URL** | Default : `wss://relay.damus.io` |

---

## Navigation tactile

| Zone de toucher | Action |
|---|---|
| Bord gauche (x < 80) | Afficher Dashboard BTC |
| Centre (x 80–240) | Lancer une interaction vocale |
| Bord droit (x > 240) | Afficher Face ₿ animée en veille |

3 points indicateurs en bas de l'écran : `● ○ ○` Ready / `○ ● ○` Dashboard / `○ ○ ●` Face

---

## Commandes vocales

| Commande | Action |
|---|---|
| "Quel est le prix du Bitcoin ?" | Prix, variation, stats réseau |
| "Envoie 100 sats à bob@wallet.com" | Paiement Lightning |
| "Je veux recevoir 500 sats" | Génère un QR code BOLT11 |
| "Mes stats wallet" | Solde et historique |
| "Statut de mes mineurs" | Hashrate Bitaxe / Braiins |
| "Poste sur Nostr : [message]" | Publie une note kind:1 |
| "Lis mes mentions" | Affiche les dernières mentions |
| "Zappe 21 sats à npub1..." | Zap Lightning via Nostr |
| "Active le relay" | Démarre le relay Nostr local (ws://IP:8080) |
| "Désactive le relay" | Arrête le relay |

---

## Architecture

```
src/
├── main.cpp              — Orchestration états, boucle principale
├── config.h/.cpp         — Configuration NVS (Preferences)
├── captive_portal.cpp    — WiFi setup + portail web
│
├── claude_api.h/.cpp     — API Claude (streaming SSE, system prompt Bitcoin)
├── tts_google.cpp        — Text-to-Speech (Groq/Google/OpenAI)
├── keyboard.h/.cpp       — Wake word + I2S microphone
│
├── bitcoin_api.h/.cpp    — mempool.space (prix, fees, blocs, hashrate)
├── fear_greed.h/.cpp     — Fear & Greed Index (api.alternative.me)
├── price_history.h/.cpp  — Ring buffer 60 points sparkline (SPIFFS)
├── mining_manager.cpp    — Braiins + Bitaxe monitoring
│
├── nwc_api.h/.cpp        — Nostr Wallet Connect NIP-47 (paiements Lightning)
├── nostr_client.h/.cpp   — Client Nostr vocal (post/read/zap, NIP-01)
├── nostr_relay.h/.cpp    — Relay Nostr embarqué (ws://IP:8080, NIP-01)
├── schnorr.h/.cpp        — Schnorr BIP-340 (mbedtls + micro-ecc secp256k1)
│
├── display.h/.cpp        — Écran ILI9341V : face ₿ animée + dashboard
├── rgb_led.h/.cpp        — LED WS2812 GPIO42 (états + animations)
├── touch.h/.cpp          — Capacitive touch (swipe detection)
│
└── semantic_memory.h/.cpp — Mémoire sémantique (faits extraits par Claude)
```

---

## Librairies

- `arduino-libraries/Arduino_GFX` — affichage ILI9341V
- `bblanchon/ArduinoJson` — JSON parsing
- `links2004/WebSockets` — WebSocketsServer (relay Nostr)
- `mbedTLS` — SHA256, crypto (fourni par ESP-IDF)
- `micro-ecc` — secp256k1 ECDH + public key derivation
- `ESP32 Arduino framework` — WiFiClientSecure, SPIFFS, I2S, esp_random

---

## License

CeCILL License — voir [LICENSE](LICENSE)

---

## Disclaimer

Projet éducatif et expérimental. Les clés privées Bitcoin/Lightning/Nostr sont stockées dans la flash de l'ESP32. Ne pas utiliser avec des montants importants. Utilisation à vos risques.
