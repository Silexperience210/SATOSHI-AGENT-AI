// claude_api.h - Interface avec l'API Claude d'Anthropic
#ifndef CLAUDE_API_H
#define CLAUDE_API_H

#include <Arduino.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <functional>
#include "config.h"

#define CLAUDE_API_URL "https://api.anthropic.com/v1/messages"
#define CLAUDE_MODEL "claude-sonnet-4-20250514"
#define KIMI_MODEL   "kimi-k2-latest"
#define MAX_RESPONSE_LENGTH 2048

class ClaudeAPI {
public:
    ClaudeAPI();

    void begin();

    // Envoyer un message avec contexte Bitcoin (réponse complète, mode non-streaming)
    bool sendMessage(const char* userMessage, String& response);

    // SSE Streaming: appelle onSentence() à chaque phrase complète reçue.
    // Retourne la réponse complète dans response.
    // onSentence(sentence) = callback appelé dès qu'une phrase est prête (TTS immédiat).
    using SentenceCallback = std::function<void(const String&)>;
    bool sendMessageStreaming(const char* userMessage, String& response, SentenceCallback onSentence);

    // Mettre a jour le contexte Bitcoin (prix, fees, etc.)
    void updateBitcoinContext(const String& context);

    // Mettre a jour le contexte Mining (Bitaxe)
    void updateMiningContext(const String& context);

    // Injecter l'historique conversationnel dans le prochain prompt
    void setConversationHistory(const String& history);

    // Injecter la memoire semantique (faits durables sur l'utilisateur)
    void setSemanticContext(const String& facts);

    // Injecter le Fear & Greed Index
    void setFearGreedContext(const String& fg);

    String getLastError() { return lastError; }

private:
    WiFiClientSecure* client;
    String lastError;
    String bitcoinContext;       // Contexte Bitcoin actuel
    String miningContext;        // Contexte Mining (Bitaxe)
    String conversationHistory;  // Historique des 5 derniers echanges
    String semanticContext;      // Faits durables sur l'utilisateur
    String fearGreedContext;     // Fear & Greed Index

    String buildSystemPrompt();
    String buildRequestBody(const char* message, bool streaming = false);
    String buildKimiRequestBody(const char* message, bool streaming = false);
    bool parseResponse(const String& jsonResponse, String& content);
    bool sendKimiMessage(const char* userMessage, String& response);
    bool sendKimiStreaming(const char* userMessage, String& fullResponse, SentenceCallback onSentence);
};

extern ClaudeAPI claudeAPI;

#endif
