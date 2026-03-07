// captive_portal.cpp - Implémentation du portail captif
#include "captive_portal.h"

CaptivePortal captivePortal;

CaptivePortal::CaptivePortal() {
    server = nullptr;
    dnsServer = nullptr;
    configComplete = false;
}

void CaptivePortal::begin() {
    Serial.println("Démarrage du portail captif...");

    // Démarrer le point d'accès
    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID, AP_PASSWORD, AP_CHANNEL);

    IPAddress apIP = WiFi.softAPIP();
    Serial.printf("AP démarré - SSID: %s, IP: %s\n", AP_SSID, apIP.toString().c_str());

    // Démarrer le serveur DNS pour captive portal
    dnsServer = new DNSServer();
    dnsServer->start(53, "*", apIP);

    // Démarrer le serveur web
    server = new WebServer(80);
    setupRoutes();
    server->begin();

    Serial.println("Portail captif prêt");

    // Afficher les instructions sur l'écran
    display.showSetupMode(AP_SSID, AP_PASSWORD);
}

void CaptivePortal::stop() {
    if (server) {
        server->stop();
        delete server;
        server = nullptr;
    }

    if (dnsServer) {
        dnsServer->stop();
        delete dnsServer;
        dnsServer = nullptr;
    }

    WiFi.softAPdisconnect(true);
    Serial.println("Portail captif arrêté");
}

void CaptivePortal::handleClient() {
    if (dnsServer) dnsServer->processNextRequest();
    if (server) server->handleClient();
}

bool CaptivePortal::isConfigurationComplete() {
    return configComplete;
}

void CaptivePortal::setupRoutes() {
    server->on("/", HTTP_GET, [this]() { handleRoot(); });
    server->on("/save", HTTP_POST, [this]() { handleSave(); });
    server->on("/scan", HTTP_GET, [this]() { handleScan(); });
    server->onNotFound([this]() { handleNotFound(); });
}

void CaptivePortal::handleRoot() {
    server->send(200, "text/html", getConfigPage());
}

// Helper: copie un arg HTTP dans un buffer en trimmant les espaces
static void copyArg(const String& val, char* dest, size_t maxLen) {
    String trimmed = val;
    trimmed.trim();
    strncpy(dest, trimmed.c_str(), maxLen - 1);
    dest[maxLen - 1] = '\0';
}

void CaptivePortal::handleSave() {
    // Validation des champs obligatoires
    String ssid = server->hasArg("ssid") ? server->arg("ssid") : "";
    ssid.trim();

    if (ssid.length() == 0) {
        server->send(400, "text/html",
            "<h2>Erreur: SSID WiFi obligatoire</h2>"
            "<a href='/'>Retour</a>");
        Serial.println("Portail: SSID manquant");
        return;
    }

    // Determiner le provider LLM choisi
    int llmProv = 0;
    if (server->hasArg("llm_provider")) llmProv = server->arg("llm_provider").toInt();

    // Valider la cle API selon le provider choisi
    if (llmProv == LLM_PROVIDER_CLAUDE) {
        String anthropic = server->hasArg("anthropic") ? server->arg("anthropic") : "";
        anthropic.trim();
        if (anthropic.length() < 10) {
            server->send(400, "text/html",
                "<h2>Erreur: Cle Anthropic invalide (trop courte)</h2>"
                "<a href='/'>Retour</a>");
            Serial.println("Portail: cle Anthropic invalide");
            return;
        }
    } else if (llmProv == LLM_PROVIDER_KIMI) {
        String kimi = server->hasArg("kimi_key") ? server->arg("kimi_key") : "";
        kimi.trim();
        if (kimi.length() < 10) {
            server->send(400, "text/html",
                "<h2>Erreur: Cle Kimi (Moonshot) invalide (trop courte)</h2>"
                "<a href='/'>Retour</a>");
            Serial.println("Portail: cle Kimi invalide");
            return;
        }
    }

    // Sauvegarder les champs valides
    copyArg(ssid, configManager.config.wifi_ssid, 64);
    if (server->hasArg("password"))
        copyArg(server->arg("password"), configManager.config.wifi_password, 64);
    if (server->hasArg("anthropic")) {
        String anthropic = server->arg("anthropic"); anthropic.trim();
        if (anthropic.length() >= 10) copyArg(anthropic.c_str(), configManager.config.anthropic_key, 128);
    }
    if (server->hasArg("groq"))
        copyArg(server->arg("groq"), configManager.config.groq_key, 128);
    if (server->hasArg("google_tts"))
        copyArg(server->arg("google_tts"), configManager.config.google_tts_key, 128);
    if (server->hasArg("tts_provider")) {
        int prov = server->arg("tts_provider").toInt();
        configManager.config.tts_provider = (prov == 1) ? 1 : 0;  // 0=Groq, 1=Google
    }
    if (server->hasArg("nwc_string"))
        copyArg(server->arg("nwc_string"), configManager.config.nwc_string, 512);
    if (server->hasArg("price_alert_high"))
        configManager.config.price_alert_high = server->arg("price_alert_high").toFloat();
    if (server->hasArg("price_alert_low"))
        configManager.config.price_alert_low = server->arg("price_alert_low").toFloat();
    if (server->hasArg("braiins"))
        copyArg(server->arg("braiins"), configManager.config.braiins_token, 128);
    if (server->hasArg("nostr_privkey"))
        copyArg(server->arg("nostr_privkey"), configManager.config.nostr_privkey, 64);
    if (server->hasArg("nostr_relay"))
        copyArg(server->arg("nostr_relay"), configManager.config.nostr_relay, 128);
    if (server->hasArg("kimi_key"))
        copyArg(server->arg("kimi_key"), configManager.config.kimi_key, 128);
    if (server->hasArg("llm_provider")) {
        int prov = server->arg("llm_provider").toInt();
        configManager.config.llm_provider = (prov == 1) ? LLM_PROVIDER_KIMI : LLM_PROVIDER_CLAUDE;
    }

    configManager.config.configured = true;
    configManager.save();

    server->send(200, "text/html", getSuccessPage());
    configComplete = true;
    Serial.println("Configuration sauvegardee via portail");
}

// Echappe les chars JSON dangereux dans un SSID
static String escapeJson(const String& s) {
    String out = "";
    for (unsigned int i = 0; i < s.length(); i++) {
        char c = s.charAt(i);
        if (c == '"')  out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c < 32) out += ' ';
        else out += c;
    }
    return out;
}

void CaptivePortal::handleScan() {
    int n = WiFi.scanNetworks();
    String json = "[";

    for (int i = 0; i < n; i++) {
        if (i > 0) json += ",";
        json += "{\"ssid\":\"" + escapeJson(WiFi.SSID(i)) +
                "\",\"rssi\":" + String(WiFi.RSSI(i)) + "}";
    }

    json += "]";
    server->send(200, "application/json", json);
}

void CaptivePortal::handleNotFound() {
    // Rediriger vers la page principale (captive portal)
    server->sendHeader("Location", "http://192.168.4.1/", true);
    server->send(302, "text/plain", "");
}

String CaptivePortal::getConfigPage() {
    return R"rawliteral(
<!DOCTYPE html>
<html>
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>SATOSHI Setup</title>
    <style>
        * { box-sizing: border-box; margin: 0; padding: 0; }
        body {
            font-family: -apple-system, BlinkMacSystemFont, 'Segoe UI', Roboto, sans-serif;
            background: linear-gradient(135deg, #1a1a2e 0%, #16213e 100%);
            min-height: 100vh;
            padding: 20px;
            color: #fff;
        }
        .container {
            max-width: 400px;
            margin: 0 auto;
        }
        .logo {
            text-align: center;
            margin-bottom: 30px;
        }
        .logo h1 {
            color: #f7931a;
            font-size: 2.5em;
            margin-bottom: 5px;
        }
        .logo p { color: #888; }
        .card {
            background: rgba(255,255,255,0.1);
            border-radius: 15px;
            padding: 25px;
            margin-bottom: 20px;
        }
        .card h2 {
            color: #f7931a;
            margin-bottom: 20px;
            font-size: 1.2em;
        }
        .form-group {
            margin-bottom: 15px;
        }
        label {
            display: block;
            margin-bottom: 5px;
            color: #ccc;
            font-size: 0.9em;
        }
        input, select {
            width: 100%;
            padding: 12px;
            border: 1px solid #444;
            border-radius: 8px;
            background: #2a2a4a;
            color: #fff;
            font-size: 16px;
        }
        input:focus {
            outline: none;
            border-color: #f7931a;
        }
        button {
            width: 100%;
            padding: 15px;
            background: #f7931a;
            color: #fff;
            border: none;
            border-radius: 8px;
            font-size: 1.1em;
            cursor: pointer;
            margin-top: 10px;
        }
        button:hover { background: #e8850f; }
        .scan-btn {
            background: #444;
            margin-bottom: 10px;
        }
        .optional { color: #666; font-size: 0.8em; }
        #networks { margin-bottom: 15px; }
    </style>
</head>
<body>
    <div class="container">
        <div class="logo">
            <h1>&#8383; SATOSHI</h1>
            <p>Assistant Bitcoin</p>
        </div>

        <form action="/save" method="POST">
            <div class="card">
                <h2>WiFi</h2>
                <button type="button" class="scan-btn" onclick="scanNetworks()">Scanner les reseaux</button>
                <div id="networks"></div>
                <div class="form-group">
                    <label>SSID</label>
                    <input type="text" name="ssid" id="ssid" required>
                </div>
                <div class="form-group">
                    <label>Mot de passe</label>
                    <input type="password" name="password">
                </div>
            </div>

            <div class="card">
                <h2>&#129504; Moteur IA</h2>
                <div class="form-group">
                    <label>Provider LLM</label>
                    <select name="llm_provider">
                        <option value="0">Claude (Anthropic)</option>
                        <option value="1">Kimi K2 (Moonshot AI)</option>
                    </select>
                </div>
                <div class="form-group">
                    <label>Cle API Anthropic <span class="optional">(si Claude)</span></label>
                    <input type="password" name="anthropic" placeholder="sk-ant-...">
                </div>
                <div class="form-group">
                    <label>Cle API Moonshot AI <span class="optional">(si Kimi)</span></label>
                    <input type="password" name="kimi_key" placeholder="sk-...">
                    <small style="color:#aaa;">Compte Moonshot AI — platform.moonshot.cn</small>
                </div>
            </div>

            <div class="card">
                <h2>Groq (Whisper STT + TTS)</h2>
                <div class="form-group">
                    <label>Cle API Groq</label>
                    <input type="password" name="groq" placeholder="gsk_...">
                </div>
            </div>

            <div class="card">
                <h2>Text-to-Speech (TTS)</h2>
                <div class="form-group">
                    <label>Provider TTS</label>
                    <select name="tts_provider">
                        <option value="0">Groq Orpheus (3600 tokens/jour)</option>
                        <option value="1">Google Cloud (4M chars/mois)</option>
                    </select>
                </div>
                <div class="form-group">
                    <label>Cle Google TTS <span class="optional">(optionnel si Groq)</span></label>
                    <input type="password" name="google_tts" placeholder="AIza...">
                </div>
            </div>

            <div class="card">
                <h2>&#9889; Wallet Bitcoin (NWC) <span class="optional">(recommande)</span></h2>
                <div class="form-group">
                    <label>NWC Connection String</label>
                    <input type="password" name="nwc_string" placeholder="nostr+walletconnect://...">
                    <small style="color:#aaa;">Compatible: Alby Hub, Zeus, Mutiny, Coinos</small>
                </div>
                <div class="form-group">
                    <label>Alerte prix haut ($) <span class="optional">(0=desactive)</span></label>
                    <input type="number" name="price_alert_high" placeholder="100000" min="0" step="1000">
                </div>
                <div class="form-group">
                    <label>Alerte prix bas ($) <span class="optional">(0=desactive)</span></label>
                    <input type="number" name="price_alert_low" placeholder="80000" min="0" step="1000">
                </div>
            </div>

            <div class="card">
                <h2>&#9889; Nostr + LN Markets</h2>
                <div class="form-group">
                    <label>Cle privee Nostr <span class="optional">(hex 64 chars — laisser vide pour auto-generer)</span></label>
                    <input type="password" name="nostr_privkey" placeholder="a1b2c3... (64 chars hex)">
                    <small style="color:#aaa;">Cle Nostr = identite sur Nostr ET cle LNURL-auth pour LN Markets. Auto-generee si vide.</small>
                </div>
                <div class="form-group">
                    <label>Relay Nostr</label>
                    <input type="text" name="nostr_relay" placeholder="wss://relay.damus.io">
                </div>
                <div class="form-group">
                    <label>LN Markets <span class="optional">(connexion auto via cle Nostr — pas de token a entrer)</span></label>
                    <small style="color:#5f5;">Dis "connecte-moi a LN Markets" pour t&#39;authentifier automatiquement via ta cle Nostr (LNURL-auth).</small>
                </div>
            </div>

            <button type="submit">Sauvegarder</button>
        </form>
    </div>

    <script>
        function scanNetworks() {
            document.getElementById('networks').innerHTML = 'Scan en cours...';
            fetch('/scan')
                .then(r => r.json())
                .then(data => {
                    let html = '<select onchange="document.getElementById(\'ssid\').value=this.value">';
                    html += '<option value="">-- Choisir un reseau --</option>';
                    data.forEach(n => {
                        html += '<option value="' + n.ssid + '">' + n.ssid + ' (' + n.rssi + ' dBm)</option>';
                    });
                    html += '</select>';
                    document.getElementById('networks').innerHTML = html;
                })
                .catch(() => {
                    document.getElementById('networks').innerHTML = 'Erreur de scan';
                });
        }
    </script>
</body>
</html>
)rawliteral";
}

String CaptivePortal::getSuccessPage() {
    return R"rawliteral(
<!DOCTYPE html>
<html>
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>SATOSHI - Configuration OK</title>
    <style>
        body {
            font-family: -apple-system, BlinkMacSystemFont, 'Segoe UI', Roboto, sans-serif;
            background: linear-gradient(135deg, #1a1a2e 0%, #16213e 100%);
            min-height: 100vh;
            display: flex;
            align-items: center;
            justify-content: center;
            color: #fff;
            text-align: center;
        }
        .success {
            background: rgba(255,255,255,0.1);
            padding: 40px;
            border-radius: 20px;
        }
        .check {
            font-size: 4em;
            color: #4caf50;
            margin-bottom: 20px;
        }
        h1 { color: #f7931a; margin-bottom: 10px; }
        p { color: #888; }
    </style>
</head>
<body>
    <div class="success">
        <div class="check">&#10004;</div>
        <h1>Configuration sauvegardee!</h1>
        <p>SATOSHI va redemarrer...</p>
    </div>
</body>
</html>
)rawliteral";
}
