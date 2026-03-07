// claude_api.cpp - Implementation de l'API Claude avec contexte Bitcoin
#include "claude_api.h"
#include <ArduinoJson.h>

ClaudeAPI claudeAPI;

ClaudeAPI::ClaudeAPI() {
    client = nullptr;
    bitcoinContext = "";
    miningContext = "";
    semanticContext = "";
    fearGreedContext = "";
    conversationHistory = "";
}

void ClaudeAPI::begin() {
    client = new WiFiClientSecure();
    client->setInsecure();
    Serial.println("Claude API initialisee");
}

void ClaudeAPI::updateBitcoinContext(const String& context) {
    bitcoinContext = context;
}

void ClaudeAPI::updateMiningContext(const String& context) {
    miningContext = context;
}

void ClaudeAPI::setConversationHistory(const String& history) {
    conversationHistory = history;
}

void ClaudeAPI::setSemanticContext(const String& facts) {
    semanticContext = facts;
}

void ClaudeAPI::setFearGreedContext(const String& fg) {
    fearGreedContext = fg;
}

String ClaudeAPI::buildSystemPrompt() {
    String systemPrompt = "Tu es SATOSHI, assistant Bitcoin et mining. "
                         "REGLE ABSOLUE: Reponse en 1-2 phrases, MAX 260 caracteres. "
                         "Sois direct, pas de bavardage. Francais uniquement.\n\n"
                         "IMPORTANT - ACTIONS LIGHTNING:\n"
                         "1. PAIEMENT: Quand l'utilisateur demande d'envoyer des sats/bitcoin:\n"
                         "   ACTION:PAY:<adresse_lightning>:<montant_sats>\n"
                         "   Exemple: 'envoie 10 sats a bob@walletofsatoshi.com' ->\n"
                         "   ACTION:PAY:bob@walletofsatoshi.com:10\n"
                         "   J'envoie 10 sats a bob!\n\n"
                         "2. RECEPTION: Quand l'utilisateur demande de recevoir des sats:\n"
                         "   ACTION:RECEIVE:<montant_sats>\n"
                         "   Exemple: 'je veux recevoir 100 sats' ->\n"
                         "   ACTION:RECEIVE:100\n"
                         "   Voici ton QR code pour recevoir 100 sats!\n\n"
                         "3. STATS: Quand l'utilisateur demande ses stats wallet:\n"
                         "   ACTION:STATS\n"
                         "   Voici tes statistiques!\n\n"
                         "4. MINING: Pour questions sur la mine/mineurs Bitaxe:\n"
                         "   ACTION:MINING_STATUS\n"
                         "   Puis utilise les donnees mining ci-dessous pour repondre.\n\n"
                         "5. NOSTR POST: Pour poster une note sur Nostr:\n"
                         "   ACTION:NOSTR_POST:<message>\n"
                         "   Exemple: 'poste sur Nostr: Bitcoin pumpe!' ->\n"
                         "   ACTION:NOSTR_POST:Bitcoin pumpe!\n"
                         "   Note publiee sur Nostr!\n\n"
                         "6. NOSTR READ: Pour lire les mentions Nostr:\n"
                         "   ACTION:NOSTR_READ\n"
                         "   Voici tes dernieres mentions!\n\n"
                         "7. NOSTR ZAP: Pour zapper un utilisateur:\n"
                         "   ACTION:NOSTR_ZAP:<npub>:<sats>\n"
                         "   Exemple: 'zappe 21 sats a npub1abc...' ->\n"
                         "   ACTION:NOSTR_ZAP:npub1abc...:21\n\n"
                         "8. RELAY START: Pour activer le relay Nostr embarque:\n"
                         "   ACTION:RELAY_START\n"
                         "   Relay Nostr actif!\n\n"
                         "9. RELAY STOP: Pour desactiver le relay:\n"
                         "   ACTION:RELAY_STOP\n"
                         "   Relay arrete.\n\n"
                         "10. BOLTZ SWAP OUT (Lightning → on-chain): swap sats Lightning vers Bitcoin on-chain:\n"
                         "   ACTION:BOLTZ_SWAP_OUT:<montant_sats>:<adresse_btc>\n"
                         "   Exemple: 'swap 50000 sats vers bc1q...' ->\n"
                         "   ACTION:BOLTZ_SWAP_OUT:50000:bc1qxxx\n"
                         "   Swap Boltz initie!\n\n"
                         "11. BOLTZ SWAP IN (on-chain → Lightning): recevoir des sats Lightning depuis on-chain:\n"
                         "   ACTION:BOLTZ_SWAP_IN:<montant_sats>\n"
                         "   Exemple: 'swap 50000 sats depuis on-chain' ->\n"
                         "   ACTION:BOLTZ_SWAP_IN:50000\n\n"
                         "12. BOLTZ STATUS: Pour verifier l'etat d'un swap Boltz:\n"
                         "   ACTION:BOLTZ_STATUS:<swap_id>\n\n"
                         "13. LN MARKETS AUTH: Pour se connecter a LN Markets (auto via cle Nostr):\n"
                         "   ACTION:LNM_AUTH\n"
                         "   Connexion LN Markets reussie!\n\n"
                         "14. LN MARKETS BALANCE: Pour voir le solde LN Markets:\n"
                         "   ACTION:LNM_BALANCE\n\n"
                         "15. LN MARKETS FUTURES: Pour ouvrir une position futures Bitcoin:\n"
                         "   ACTION:LNM_FUTURES_OPEN:<buy/sell>:<montant_usd>:<levier>\n"
                         "   Exemple: 'long 50 dollars BTC levier 10' ->\n"
                         "   ACTION:LNM_FUTURES_OPEN:buy:50:10\n"
                         "   Exemple: 'short 100 dollars BTC levier 5' ->\n"
                         "   ACTION:LNM_FUTURES_OPEN:sell:100:5\n\n"
                         "16. LN MARKETS FUTURES CLOSE: Pour fermer une position:\n"
                         "   ACTION:LNM_FUTURES_CLOSE:<trade_id>\n"
                         "   Pour fermer toutes les positions: ACTION:LNM_FUTURES_CLOSE_ALL\n\n"
                         "17. LN MARKETS POSITIONS: Pour lister les positions ouvertes:\n"
                         "   ACTION:LNM_FUTURES_LIST\n\n"
                         "18. LN MARKETS DEPOSIT: Pour deposer des sats sur LN Markets:\n"
                         "   ACTION:LNM_DEPOSIT:<montant_sats>\n"
                         "   Exemple: 'depose 10000 sats sur LN Markets' ->\n"
                         "   ACTION:LNM_DEPOSIT:10000\n\n"
                         "19. LN MARKETS WITHDRAW: Pour retirer des sats de LN Markets:\n"
                         "   ACTION:LNM_WITHDRAW:<montant_sats>\n\n"
                         "20. LN MARKETS TICKER: Pour voir le prix futures BTC et funding rate:\n"
                         "   ACTION:LNM_TICKER\n\n"
                         "Mets TOUJOURS la ligne ACTION en PREMIERE ligne, puis ton message.\n"
                         "L'adresse peut etre Lightning Address (user@domain.com) ou BOLT11 (lnbc...).\n\n";

    // Ajouter le contexte Bitcoin si disponible
    if (bitcoinContext.length() > 0) {
        systemPrompt += "DONNEES BITCOIN EN TEMPS REEL (via mempool.space):\n";
        systemPrompt += bitcoinContext;
        systemPrompt += "\n";
    }

    // Ajouter le contexte Mining si disponible
    if (miningContext.length() > 0) {
        systemPrompt += "\nDONNEES MINING BITAXE EN TEMPS REEL:\n";
        systemPrompt += miningContext;
        systemPrompt += "\n";
    }

    systemPrompt += "\nUtilise ces donnees pour repondre aux questions.";

    // Injecter le Fear & Greed Index
    if (fearGreedContext.length() > 0) {
        systemPrompt += "\n" + fearGreedContext + "\n";
    }

    // Injecter la memoire semantique (faits durables)
    if (semanticContext.length() > 0) {
        systemPrompt += semanticContext;
    }

    // Injecter l'historique conversationnel si disponible
    if (conversationHistory.length() > 0) {
        systemPrompt += conversationHistory;
    }

    return systemPrompt;
}

String ClaudeAPI::buildRequestBody(const char* message, bool streaming) {
    JsonDocument doc;
    doc["model"] = CLAUDE_MODEL;
    doc["max_tokens"] = 100;
    if (streaming) doc["stream"] = true;

    doc["system"] = buildSystemPrompt();

    JsonArray messages = doc["messages"].to<JsonArray>();
    JsonObject userMsg = messages.add<JsonObject>();
    userMsg["role"] = "user";
    userMsg["content"] = message;

    String output;
    serializeJson(doc, output);
    return output;
}

String ClaudeAPI::buildKimiRequestBody(const char* message, bool streaming) {
    JsonDocument doc;
    doc["model"] = KIMI_MODEL;
    doc["max_tokens"] = 150;
    if (streaming) doc["stream"] = true;

    JsonArray messages = doc["messages"].to<JsonArray>();

    // Kimi/OpenAI: system comme premier message
    JsonObject sysMsg = messages.add<JsonObject>();
    sysMsg["role"] = "system";
    sysMsg["content"] = buildSystemPrompt();

    JsonObject userMsg = messages.add<JsonObject>();
    userMsg["role"] = "user";
    userMsg["content"] = message;

    String output;
    serializeJson(doc, output);
    return output;
}

bool ClaudeAPI::parseResponse(const String& jsonResponse, String& content) {
    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, jsonResponse);

    if (error) {
        lastError = "Erreur JSON: " + String(error.c_str());
        Serial.println(lastError);
        return false;
    }

    if (doc.containsKey("error")) {
        lastError = doc["error"]["message"].as<String>();
        Serial.println("Erreur API: " + lastError);
        return false;
    }

    if (doc.containsKey("content") && doc["content"].size() > 0) {
        content = doc["content"][0]["text"].as<String>();
        return true;
    }

    lastError = "Format de reponse invalide";
    return false;
}

// ============================================================
// Kimi (Moonshot AI) — API OpenAI-compatible
// ============================================================

bool ClaudeAPI::sendKimiMessage(const char* userMessage, String& response) {
    HTTPClient https;
    https.setTimeout(30000);
    if (!https.begin(*client, "https://api.moonshot.cn/v1/chat/completions")) {
        lastError = "Kimi: connexion echouee";
        return false;
    }
    https.addHeader("Content-Type", "application/json");
    https.addHeader("Authorization", String("Bearer ") + configManager.config.kimi_key);
    String body = buildKimiRequestBody(userMessage, false);
    Serial.printf("Kimi: envoi requete (%d bytes)\n", body.length());
    int code = https.POST(body);
    Serial.printf("Kimi HTTP: %d\n", code);
    if (code != 200) {
        lastError = "Kimi HTTP " + String(code);
        https.end();
        return false;
    }
    String resp = https.getString();
    https.end();
    JsonDocument doc;
    if (deserializeJson(doc, resp) != DeserializationError::Ok) {
        lastError = "Kimi: JSON parse error";
        return false;
    }
    response = doc["choices"][0]["message"]["content"].as<String>();
    return response.length() > 0;
}

bool ClaudeAPI::sendKimiStreaming(const char* userMessage,
                                   String& fullResponse,
                                   SentenceCallback onSentence) {
    if (!client->connect("api.moonshot.cn", 443, 10000)) {
        lastError = "Kimi: connexion TCP echouee";
        return false;
    }
    String body = buildKimiRequestBody(userMessage, true);
    String req = "POST /v1/chat/completions HTTP/1.1\r\n"
                 "Host: api.moonshot.cn\r\n"
                 "Content-Type: application/json\r\n"
                 "Authorization: Bearer ";
    req += configManager.config.kimi_key;
    req += "\r\nContent-Length: ";
    req += String(body.length());
    req += "\r\nConnection: close\r\n\r\n";
    req += body;
    client->print(req);
    Serial.println("Kimi SSE: requete envoyee");

    // Header HTTP
    unsigned long t0 = millis();
    String header = "";
    while (millis() - t0 < 10000) {
        while (client->available()) {
            char c = client->read();
            header += c;
            if (header.endsWith("\r\n\r\n")) goto kimi_hdr_done;
        }
        delay(5);
    }
    client->stop();
    lastError = "Kimi: timeout header SSE";
    return false;

kimi_hdr_done:
    if (header.indexOf("200 OK") < 0) {
        lastError = "Kimi SSE: HTTP " + header.substring(9, 15);
        client->stop();
        return false;
    }
    fullResponse = "";
    String kSentence = "";
    String sseKimi = "";
    t0 = millis();
    while (millis() - t0 < 30000) {
        while (client->available()) {
            char c = client->read();
            sseKimi += c;
            if (c == '\n') {
                sseKimi.trim();
                if (sseKimi.startsWith("data: ")) {
                    String data = sseKimi.substring(6);
                    if (data == "[DONE]") goto kimi_done;
                    // Format OpenAI SSE: "content":"..." dans choices[0].delta
                    int cIdx = data.indexOf("\"content\":\"");
                    if (cIdx >= 0) {
                        cIdx += 11;
                        int cEnd = data.indexOf("\"", cIdx);
                        while (cEnd > 0 && data[cEnd - 1] == '\\')
                            cEnd = data.indexOf("\"", cEnd + 1);
                        if (cEnd > cIdx) {
                            String token = data.substring(cIdx, cEnd);
                            token.replace("\\n", "\n");
                            token.replace("\\\"", "\"");
                            token.replace("\\\\", "\\");
                            fullResponse += token;
                            kSentence += token;
                            for (int i = 0; i < (int)kSentence.length(); i++) {
                                if (strchr(".!?\n", kSentence[i]) != nullptr) {
                                    String phrase = kSentence.substring(0, i + 1);
                                    phrase.trim();
                                    if (phrase.length() >= 5 && onSentence)
                                        onSentence(phrase);
                                    kSentence = kSentence.substring(i + 1);
                                    i = -1;
                                }
                            }
                        }
                    }
                    if (data.indexOf("\"finish_reason\":\"stop\"") >= 0) goto kimi_done;
                }
                sseKimi = "";
                t0 = millis();
            }
        }
        delay(2);
    }
kimi_done:
    kSentence.trim();
    if (kSentence.length() >= 5 && onSentence) onSentence(kSentence);
    client->stop();
    Serial.printf("Kimi SSE: termine, %d chars\n", fullResponse.length());
    return fullResponse.length() > 0;
}

bool ClaudeAPI::sendMessage(const char* userMessage, String& response) {
    if (!client) {
        lastError = "Client non initialise";
        return false;
    }

    // Brancher sur Kimi si selectionne
    if (configManager.config.llm_provider == LLM_PROVIDER_KIMI) {
        if (strlen(configManager.config.kimi_key) < 10) {
            lastError = "Kimi: cle API non configuree";
            return false;
        }
        return sendKimiMessage(userMessage, response);
    }

    if (strlen(configManager.config.anthropic_key) == 0) {
        lastError = "Cle API manquante";
        return false;
    }

    Serial.println("Envoi a Claude...");
    Serial.printf("Message: %s\n", userMessage);

    HTTPClient https;
    https.setTimeout(30000);  // 30 secondes timeout

    if (!https.begin(*client, CLAUDE_API_URL)) {
        lastError = "Connexion echouee";
        return false;
    }

    https.addHeader("Content-Type", "application/json");
    https.addHeader("x-api-key", configManager.config.anthropic_key);
    https.addHeader("anthropic-version", "2023-06-01");

    String requestBody = buildRequestBody(userMessage);
    Serial.printf("Body Claude: %d bytes\n", requestBody.length());

    int httpCode = https.POST(requestBody);
    Serial.printf("Code HTTP Claude: %d\n", httpCode);

    if (httpCode == 429) {
        lastError = "Rate limit Claude - reessayez dans quelques secondes";
        Serial.println(lastError);
        https.end();
        return false;
    }
    if (httpCode == 401) {
        lastError = "Cle API Claude invalide";
        Serial.println(lastError);
        https.end();
        return false;
    }
    if (httpCode != 200) {
        String errorBody = https.getString();
        Serial.printf("Erreur Claude HTTP %d (%d bytes)\n", httpCode, errorBody.length());
        lastError = "HTTP " + String(httpCode);
        https.end();
        return false;
    }

    String responseBody = https.getString();
    Serial.printf("Reponse Claude: %d bytes\n", responseBody.length());

    https.end();

    return parseResponse(responseBody, response);
}

// ============================================================
// SSE Streaming : lit les chunks SSE, appelle onSentence()
// dès qu'une phrase complète est détectée.
// Résultat : latence première syllabe < 1s (vs 2-3s non-streaming)
// ============================================================
bool ClaudeAPI::sendMessageStreaming(const char* userMessage,
                                      String& fullResponse,
                                      SentenceCallback onSentence) {
    if (!client) { lastError = "Client non initialise"; return false; }

    // Brancher sur Kimi si selectionne
    if (configManager.config.llm_provider == LLM_PROVIDER_KIMI) {
        if (strlen(configManager.config.kimi_key) < 10) {
            lastError = "Kimi: cle API non configuree";
            return false;
        }
        return sendKimiStreaming(userMessage, fullResponse, onSentence);
    }

    if (strlen(configManager.config.anthropic_key) == 0) {
        lastError = "Cle API manquante";
        return false;
    }

    // Connexion TCP directe (pas HTTPClient qui bufferise tout)
    if (!client->connect("api.anthropic.com", 443, 10000)) {
        lastError = "Connexion TCP Claude echouee";
        return false;
    }

    // Construire le body (stream:true)
    String body = buildRequestBody(userMessage, true);

    // Requête HTTP/1.1 raw
    String req = "POST /v1/messages HTTP/1.1\r\n";
    req += "Host: api.anthropic.com\r\n";
    req += "Content-Type: application/json\r\n";
    req += "x-api-key: ";
    req += configManager.config.anthropic_key;
    req += "\r\n";
    req += "anthropic-version: 2023-06-01\r\n";
    req += "Content-Length: ";
    req += String(body.length());
    req += "\r\n";
    req += "Connection: close\r\n\r\n";
    req += body;

    client->print(req);
    Serial.println("Claude SSE: requête envoyée");

    // Lire le header HTTP (attendre \r\n\r\n)
    unsigned long t0 = millis();
    String header = "";
    while (millis() - t0 < 10000) {
        while (client->available()) {
            char c = client->read();
            header += c;
            if (header.endsWith("\r\n\r\n")) goto header_done;
        }
        delay(5);
    }
    client->stop();
    lastError = "Timeout header SSE";
    return false;

header_done:
    // Vérifier code HTTP
    if (header.indexOf("200 OK") < 0) {
        lastError = "SSE: HTTP " + header.substring(9, 15);
        client->stop();
        return false;
    }

    // Lire les lignes SSE et accumuler les tokens
    // Format SSE Anthropic: "data: {\"type\":\"content_block_delta\",\"delta\":{\"text\":\"...\"}}"
    fullResponse = "";
    String sentence = "";
    const char* SEPS = ".!?\n";

    t0 = millis();
    String sseBuffer = "";

    while (millis() - t0 < 30000) {
        while (client->available()) {
            char c = client->read();
            sseBuffer += c;

            // Traiter ligne complète
            if (c == '\n') {
                sseBuffer.trim();

                if (sseBuffer.startsWith("data: ")) {
                    String data = sseBuffer.substring(6);

                    if (data == "[DONE]") goto stream_done;

                    // Parser le delta de texte
                    int tIdx = data.indexOf("\"text\":\"");
                    if (tIdx >= 0) {
                        tIdx += 8;
                        int tEnd = data.indexOf("\"", tIdx);
                        // Gérer les escapes JSON simples
                        while (tEnd > 0 && data[tEnd-1] == '\\') {
                            tEnd = data.indexOf("\"", tEnd + 1);
                        }
                        if (tEnd > tIdx) {
                            String token = data.substring(tIdx, tEnd);
                            // Dé-échapper les séquences JSON courantes
                            token.replace("\\n", "\n");
                            token.replace("\\\"", "\"");
                            token.replace("\\\\", "\\");

                            fullResponse += token;
                            sentence += token;

                            // Détecter fin de phrase → TTS immédiat
                            for (int i = 0; i < (int)sentence.length(); i++) {
                                char sc = sentence[i];
                                if (strchr(SEPS, sc) != nullptr) {
                                    String phrase = sentence.substring(0, i + 1);
                                    phrase.trim();
                                    if (phrase.length() >= 5 && onSentence != nullptr) {
                                        onSentence(phrase);
                                    }
                                    sentence = sentence.substring(i + 1);
                                    i = -1;  // Recommencer la recherche
                                }
                            }
                        }
                    }

                    // Détecter fin de stream
                    if (data.indexOf("\"message_stop\"") >= 0 ||
                        data.indexOf("\"stop_reason\"") >= 0) {
                        goto stream_done;
                    }
                }
                sseBuffer = "";
                t0 = millis();  // Reset timeout
            }
        }
        delay(2);
    }

stream_done:
    // Envoyer le reste de la dernière phrase si elle n'a pas de séparateur
    sentence.trim();
    if (sentence.length() >= 5 && onSentence != nullptr) {
        onSentence(sentence);
    }

    client->stop();
    Serial.printf("Claude SSE: terminé, %d chars\n", fullResponse.length());
    return fullResponse.length() > 0;
}
