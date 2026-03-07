// display.cpp - Implementation affichage SATOSHI AGENT AI ES3C28P ILI9341V
#include "display.h"
#include "qrcode.h"
#include "mining_manager.h"
#include "guy_fawkes.h"
#include "bitcoin_api.h"

Display display;

// Fonction pour convertir les caractères UTF-8 accentués en ASCII
// Gère les caractères français courants (é, è, ê, à, ù, ç, etc.)
static void utf8ToAscii(char* dest, const char* src, size_t maxLen) {
    size_t i = 0, j = 0;
    while (src[i] && j < maxLen - 1) {
        unsigned char c = (unsigned char)src[i];

        if (c < 0x80) {
            // ASCII standard
            dest[j++] = src[i++];
        } else if ((c & 0xE0) == 0xC0) {
            // Caractère UTF-8 sur 2 octets
            unsigned char c2 = (unsigned char)src[i + 1];
            uint16_t code = ((c & 0x1F) << 6) | (c2 & 0x3F);

            // Remplacements français
            switch (code) {
                case 0xE0: dest[j++] = 'a'; break;  // à
                case 0xE2: dest[j++] = 'a'; break;  // â
                case 0xE4: dest[j++] = 'a'; break;  // ä
                case 0xE8: dest[j++] = 'e'; break;  // è
                case 0xE9: dest[j++] = 'e'; break;  // é
                case 0xEA: dest[j++] = 'e'; break;  // ê
                case 0xEB: dest[j++] = 'e'; break;  // ë
                case 0xEC: dest[j++] = 'i'; break;  // ì
                case 0xEE: dest[j++] = 'i'; break;  // î
                case 0xEF: dest[j++] = 'i'; break;  // ï
                case 0xF2: dest[j++] = 'o'; break;  // ò
                case 0xF4: dest[j++] = 'o'; break;  // ô
                case 0xF6: dest[j++] = 'o'; break;  // ö
                case 0xF9: dest[j++] = 'u'; break;  // ù
                case 0xFB: dest[j++] = 'u'; break;  // û
                case 0xFC: dest[j++] = 'u'; break;  // ü
                case 0xE7: dest[j++] = 'c'; break;  // ç
                case 0xC0: dest[j++] = 'A'; break;  // À
                case 0xC2: dest[j++] = 'A'; break;  // Â
                case 0xC8: dest[j++] = 'E'; break;  // È
                case 0xC9: dest[j++] = 'E'; break;  // É
                case 0xCA: dest[j++] = 'E'; break;  // Ê
                case 0xCE: dest[j++] = 'I'; break;  // Î
                case 0xD4: dest[j++] = 'O'; break;  // Ô
                case 0xD9: dest[j++] = 'U'; break;  // Ù
                case 0xDB: dest[j++] = 'U'; break;  // Û
                case 0xC7: dest[j++] = 'C'; break;  // Ç
                case 0xB0: dest[j++] = '*'; break;  // ° (degré)
                default: dest[j++] = '?'; break;
            }
            i += 2;
        } else if ((c & 0xF0) == 0xE0) {
            // Caractère UTF-8 sur 3 octets (euro, etc.)
            dest[j++] = '?';
            i += 3;
        } else if ((c & 0xF8) == 0xF0) {
            // Caractère UTF-8 sur 4 octets (emojis)
            dest[j++] = ' ';
            i += 4;
        } else {
            // Octet invalide
            i++;
        }
    }
    dest[j] = '\0';
}

Display::Display() {
    // SPI pour ILI9341V
    bus = new Arduino_ESP32SPI(
        PIN_LCD_DC,     // DC
        PIN_LCD_CS,     // CS
        PIN_LCD_SCLK,   // SCK
        PIN_LCD_MOSI,   // MOSI
        PIN_LCD_MISO,   // MISO
        FSPI            // SPI bus (FSPI for ESP32-S3)
    );

    // ILI9341 driver (240x320)
    gfx = new Arduino_ILI9341(
        bus,
        PIN_LCD_RST,    // RST (-1 = shared with ESP32 reset)
        0,              // Rotation
        false           // IPS mode (false for standard TFT)
    );
}

bool Display::begin() {
    // Configurer le backlight
    pinMode(PIN_LCD_BL, OUTPUT);
    digitalWrite(PIN_LCD_BL, HIGH);  // Allumer le backlight

    if (!gfx->begin()) {
        Serial.println("Erreur: Échec initialisation ILI9341");
        return false;
    }

    gfx->setRotation(1);  // Paysage (320x240) - rotation 90 degrés
    gfx->invertDisplay(true);  // Inverser les couleurs pour ce panel
    clear();

    Serial.printf("Display ILI9341 initialisé: %dx%d\n", SCREEN_WIDTH, SCREEN_HEIGHT);
    return true;
}

void Display::clear() {
    gfx->fillScreen(COLOR_BLACK);
}

void Display::drawCenteredText(const char* text, int y, uint16_t color, int textSize) {
    // Convertir UTF-8 en ASCII pour affichage
    char asciiText[256];
    utf8ToAscii(asciiText, text, sizeof(asciiText));

    gfx->setTextSize(textSize);
    gfx->setTextColor(color);

    int16_t x1, y1;
    uint16_t w, h;
    gfx->getTextBounds(asciiText, 0, 0, &x1, &y1, &w, &h);

    int x = (SCREEN_WIDTH - w) / 2;
    gfx->setCursor(x, y);
    gfx->print(asciiText);
}

void Display::drawBitcoinLogo(int x, int y, int size) {
    gfx->fillCircle(x, y, size, COLOR_ORANGE);
    gfx->setTextSize(size / 8);
    gfx->setTextColor(COLOR_WHITE);

    int16_t x1, y1;
    uint16_t w, h;
    gfx->getTextBounds("B", 0, 0, &x1, &y1, &w, &h);
    gfx->setCursor(x - w/2, y - h/2);
    gfx->print("B");
}

void Display::drawMicIcon(int x, int y, bool active) {
    uint16_t color = active ? COLOR_RED : COLOR_LIGHT_GRAY;
    // Microphone simple (sans drawArc qui peut crasher)
    gfx->fillRoundRect(x - 6, y - 15, 12, 20, 5, color);
    // Arc simplifié avec lignes
    gfx->drawLine(x - 10, y + 5, x - 10, y + 10, color);
    gfx->drawLine(x + 10, y + 5, x + 10, y + 10, color);
    gfx->drawLine(x - 10, y + 10, x, y + 15, color);
    gfx->drawLine(x + 10, y + 10, x, y + 15, color);
    gfx->drawLine(x, y + 15, x, y + 20, color);
    gfx->drawLine(x - 6, y + 20, x + 6, y + 20, color);
}

void Display::drawSpeakerIcon(int x, int y, bool active) {
    uint16_t color = active ? COLOR_GREEN : COLOR_LIGHT_GRAY;
    // Speaker simple (sans drawArc qui peut crasher)
    gfx->fillRect(x - 8, y - 6, 8, 12, color);
    gfx->fillTriangle(x, y - 12, x, y + 12, x + 12, y, color);
    if (active) {
        // Ondes simplifiées avec lignes
        gfx->drawLine(x + 14, y - 4, x + 18, y - 6, color);
        gfx->drawLine(x + 14, y + 4, x + 18, y + 6, color);
    }
}

void Display::showWelcome() {
    // Splash screen Bitcoin minimaliste — dessin instantané, aucun delay
    gfx->fillScreen(0x0000);  // Noir pur

    int cx = SCREEN_WIDTH / 2;   // 160
    int cy = SCREEN_HEIGHT / 2 - 15;  // 105

    // Glow orange concentrique (Bitcoin coin)
    gfx->fillCircle(cx, cy, 58, 0x1000);  // rouge très sombre
    gfx->fillCircle(cx, cy, 52, 0x2100);  // orange très sombre
    gfx->fillCircle(cx, cy, 46, 0x5200);  // orange sombre
    gfx->fillCircle(cx, cy, 40, 0xA400);  // orange moyen
    gfx->fillCircle(cx, cy, 34, 0xD520);  // orange vif
    gfx->fillCircle(cx, cy, 28, 0xFD20);  // orange Bitcoin

    // Lettre B centrée (symbole Bitcoin)
    gfx->setTextColor(0xFFFF);  // Blanc
    gfx->setTextSize(4);
    gfx->setCursor(cx - 11, cy - 14);
    gfx->print("B");

    // Ligne séparatrice fine orange
    gfx->drawFastHLine(cx - 70, cy + 52, 140, 0xFD20);

    // Titre SATOSHI
    gfx->setTextColor(0xFD20);  // Orange Bitcoin
    gfx->setTextSize(3);
    gfx->setCursor(cx - 63, cy + 62);
    gfx->print("SATOSHI");

    // Sous-titre
    gfx->setTextColor(0x8410);  // Gris
    gfx->setTextSize(1);
    gfx->setCursor(cx - 62, cy + 95);
    gfx->print("Bitcoin Voice Assistant");
}

void Display::showSetupMode(const char* ssid, const char* password) {
    clear();

    drawCenteredText("Configuration", 15, COLOR_ORANGE, 2);

    drawCenteredText("Connectez-vous au WiFi:", 50, COLOR_WHITE, 1);

    char buf[80];
    snprintf(buf, sizeof(buf), "SSID: %s", ssid);
    drawCenteredText(buf, 80, COLOR_GREEN, 2);

    snprintf(buf, sizeof(buf), "Pass: %s", password);
    drawCenteredText(buf, 110, COLOR_GREEN, 2);

    drawCenteredText("Puis ouvrez:", 150, COLOR_WHITE, 1);
    drawCenteredText("http://192.168.4.1", 175, COLOR_ORANGE, 2);
}

void Display::showConnecting(const char* ssid) {
    clear();

    drawBitcoinLogo(SCREEN_WIDTH / 2, 60, 35);

    drawCenteredText("Connexion...", 120, COLOR_WHITE, 2);

    char buf[80];
    snprintf(buf, sizeof(buf), "%s", ssid);
    drawCenteredText(buf, 160, COLOR_ORANGE, 2);
}

void Display::showConnected(const char* ip) {
    clear();

    drawBitcoinLogo(SCREEN_WIDTH / 2, 60, 35);

    drawCenteredText("Connecté!", 120, COLOR_GREEN, 2);

    char buf[80];
    snprintf(buf, sizeof(buf), "IP: %s", ip);
    drawCenteredText(buf, 160, COLOR_WHITE, 2);
}

void Display::showError(const char* message) {
    clear();

    drawCenteredText("Erreur", 80, COLOR_RED, 2);
    drawCenteredText(message, 150, COLOR_WHITE, 2);
}

void Display::showMessage(const char* title, const char* message) {
    clear();

    drawCenteredText(title, 80, COLOR_ORANGE, 2);
    drawCenteredText(message, 160, COLOR_WHITE, 2);
}

void Display::showSatoshiReady() {
    clear();

    // Mode paysage: masque Guy Fawkes à gauche (remplace le logo Bitcoin)
    guyFawkes.drawMini(gfx, 50, 50, 55);

    // Yeux orange brillants sur le masque mini (taille reduite)
    int cx = 50, cy = 50, size = 55;
    int eyeY = cy - size * 0.02;
    int eyeSpacing = size * 0.18;
    int eyeW = size * 0.07;  // Reduit de 0.09 a 0.07
    int eyeH = size * 0.035; // Reduit de 0.04 a 0.035
    // Halo orange
    gfx->fillEllipse(cx - eyeSpacing, eyeY, eyeW + 1, eyeH + 1, 0xC300);
    gfx->fillEllipse(cx + eyeSpacing, eyeY, eyeW + 1, eyeH + 1, 0xC300);
    // Coeur orange vif
    gfx->fillEllipse(cx - eyeSpacing, eyeY, eyeW, eyeH, COLOR_ORANGE);
    gfx->fillEllipse(cx + eyeSpacing, eyeY, eyeW, eyeH, COLOR_ORANGE);

    gfx->setTextSize(3);
    gfx->setTextColor(COLOR_ORANGE);
    gfx->setCursor(100, 10);
    gfx->print("SATOSHI");

    gfx->setTextSize(1);
    gfx->setTextColor(COLOR_LIGHT_GRAY);
    gfx->setCursor(100, 42);
    gfx->print("Assistant Bitcoin");

    // Barre de données live Bitcoin
    BitcoinPrice price = bitcoinAPI.getPrice();
    int blockHeight = bitcoinAPI.getBlockHeight();
    BitcoinFees fees = bitcoinAPI.getFees();

    if (price.valid || blockHeight > 0) {
        // Fond légèrement différent pour la zone data
        gfx->fillRect(95, 55, 220, 38, 0x1082);  // Gris très sombre

        gfx->setTextSize(1);
        if (price.valid) {
            gfx->setTextColor(COLOR_GREEN);
            gfx->setCursor(100, 58);
            char priceBuf[24];
            snprintf(priceBuf, sizeof(priceBuf), "$%.0f", price.usd);
            gfx->print(priceBuf);
        }
        if (blockHeight > 0) {
            gfx->setTextColor(COLOR_ORANGE);
            gfx->setCursor(170, 58);
            char blockBuf[16];
            snprintf(blockBuf, sizeof(blockBuf), "#%d", blockHeight);
            gfx->print(blockBuf);
        }
        if (fees.valid) {
            gfx->setTextColor(COLOR_LIGHT_GRAY);
            gfx->setCursor(100, 74);
            char feesBuf[32];
            snprintf(feesBuf, sizeof(feesBuf), "Fees: %d/%d sat/vB",
                     fees.hourFee, fees.fastestFee);
            gfx->print(feesBuf);
        }
    }

    // Boutons en mode paysage - 4 boutons sur 2 lignes
    // Ligne 1: ECRIRE, MINING
    drawButton(10, 100, 145, 45, "ECRIRE", COLOR_GREEN, COLOR_WHITE);
    drawButton(165, 100, 145, 45, "MINING", COLOR_ORANGE, COLOR_WHITE);

    // Ligne 2: INVOICE 21, PARLER
    drawButton(10, 155, 145, 45, "INVOICE", COLOR_ORANGE, COLOR_WHITE);
    drawButton(165, 155, 145, 45, "PARLER", COLOR_GREEN, COLOR_WHITE);
}

void Display::drawButton(int x, int y, int w, int h, const char* label, uint16_t bgColor, uint16_t textColor) {
    // Rectangle arrondi pour le bouton
    gfx->fillRoundRect(x, y, w, h, 8, bgColor);
    gfx->drawRoundRect(x, y, w, h, 8, COLOR_WHITE);

    // Centrer le texte dans le bouton
    gfx->setTextSize(2);
    gfx->setTextColor(textColor);

    int16_t x1, y1;
    uint16_t tw, th;
    gfx->getTextBounds(label, 0, 0, &x1, &y1, &tw, &th);

    int textX = x + (w - tw) / 2;
    int textY = y + (h - th) / 2;
    gfx->setCursor(textX, textY);
    gfx->print(label);
}

void Display::showListening() {
    clear();

    // Mode paysage 320x240 — masque à gauche, info à droite
    guyFawkes.drawMini(gfx, 55, SCREEN_HEIGHT / 2, 70);

    // Cercle d'écoute (bleu pulsant)
    gfx->fillCircle(200, SCREEN_HEIGHT / 2, 45, COLOR_BLUE);
    drawMicIcon(200, SCREEN_HEIGHT / 2, true);

    drawCenteredText("Ecoute...", 15, COLOR_BLUE, 2);
    drawCenteredText("Parlez maintenant", SCREEN_HEIGHT - 20, COLOR_WHITE, 1);
}

void Display::showRecording() {
    clear();

    guyFawkes.drawMini(gfx, 55, SCREEN_HEIGHT / 2, 70);

    // Cercle rouge + anneaux de pulsation
    gfx->drawCircle(220, SCREEN_HEIGHT / 2, 55, COLOR_RED);
    gfx->drawCircle(220, SCREEN_HEIGHT / 2, 48, COLOR_RED);
    gfx->fillCircle(220, SCREEN_HEIGHT / 2, 40, COLOR_RED);
    drawMicIcon(220, SCREEN_HEIGHT / 2, true);

    drawCenteredText("Enregistrement", 15, COLOR_RED, 2);
    drawCenteredText("Parlez clairement", SCREEN_HEIGHT - 20, COLOR_WHITE, 1);
}

void Display::showThinking() {
    clear();

    guyFawkes.drawMini(gfx, 55, SCREEN_HEIGHT / 2, 70);

    // Points de reflexion au centre droit
    gfx->setTextSize(4);
    gfx->setTextColor(COLOR_ORANGE);
    gfx->setCursor(140, SCREEN_HEIGHT / 2 - 20);
    gfx->print("...");

    drawCenteredText("Reflexion", 15, COLOR_ORANGE, 2);
    drawCenteredText("Patientez...", SCREEN_HEIGHT - 20, COLOR_WHITE, 1);
}

void Display::showSpeaking() {
    clear();

    guyFawkes.drawMini(gfx, 55, SCREEN_HEIGHT / 2, 70);

    // Cercle vert speaker
    gfx->fillCircle(220, SCREEN_HEIGHT / 2, 45, COLOR_GREEN);
    drawSpeakerIcon(220, SCREEN_HEIGHT / 2, true);

    drawCenteredText("SATOSHI", 15, COLOR_ORANGE, 2);
    drawCenteredText("Parle...", SCREEN_HEIGHT - 20, COLOR_WHITE, 1);
}

void Display::showVolumeLevel(int level) {
    // Barre de volume en bas de l'écran
    int barWidth = (SCREEN_WIDTH - 40) * level / 100;
    gfx->fillRect(20, SCREEN_HEIGHT - 25, SCREEN_WIDTH - 40, 15, COLOR_DARK_GRAY);
    gfx->fillRect(20, SCREEN_HEIGHT - 25, barWidth, 15, COLOR_GREEN);
}

void Display::showResponse(const char* response) {
    clear();

    // Header
    gfx->fillRect(0, 0, SCREEN_WIDTH, 40, COLOR_ORANGE);
    gfx->setTextSize(2);
    gfx->setTextColor(COLOR_WHITE);
    gfx->setCursor(10, 12);
    gfx->print("SATOSHI");

    // Zone de réponse
    drawWrappedText(response, 10, 55, SCREEN_WIDTH - 20, COLOR_WHITE, 2);
}

void Display::showConversation(const char* userText, const char* satoshiText) {
    clear();

    // Header
    gfx->fillRect(0, 0, SCREEN_WIDTH, 35, COLOR_ORANGE);
    gfx->setTextSize(2);
    gfx->setTextColor(COLOR_WHITE);
    gfx->setCursor(10, 10);
    gfx->print("SATOSHI");

    // Message utilisateur
    gfx->setTextSize(1);
    gfx->setTextColor(COLOR_LIGHT_GRAY);
    gfx->setCursor(10, 45);
    gfx->print("Vous:");

    drawWrappedText(userText, 10, 58, SCREEN_WIDTH - 20, COLOR_BLUE, 1);

    // Ligne de séparation
    gfx->drawLine(10, 110, SCREEN_WIDTH - 10, 110, COLOR_DARK_GRAY);

    // Réponse SATOSHI
    gfx->setTextSize(1);
    gfx->setTextColor(COLOR_ORANGE);
    gfx->setCursor(10, 120);
    gfx->print("SATOSHI:");

    drawWrappedText(satoshiText, 10, 135, SCREEN_WIDTH - 20, COLOR_WHITE, 1);
}

void Display::showInvoice(const char* bolt11, int64_t amountSats) {
    clear();

    // Header
    gfx->fillRect(0, 0, SCREEN_WIDTH, 30, COLOR_ORANGE);
    gfx->setTextSize(2);
    gfx->setTextColor(COLOR_WHITE);
    gfx->setCursor(10, 7);
    gfx->print("INVOICE");

    // Montant
    char amountStr[32];
    snprintf(amountStr, sizeof(amountStr), "%lld sats", amountSats);
    gfx->setCursor(SCREEN_WIDTH - 90, 7);
    gfx->print(amountStr);

    // Préparer le texte du QR - BOLT11 en majuscules pour meilleure compression
    String qrText = String(bolt11);
    qrText.toUpperCase();

    // Déterminer la version QR nécessaire selon la longueur
    // Version 10 = 57x57 modules, ~174 alphanumériques avec ECC_LOW
    // Version 15 = 77x77 modules, ~412 alphanumériques avec ECC_LOW
    // Version 20 = 97x97 modules, ~858 alphanumériques avec ECC_LOW
    int qrVersion = 10;
    int textLen = qrText.length();

    if (textLen > 400) {
        qrVersion = 20;
    } else if (textLen > 174) {
        qrVersion = 15;
    }

    Serial.printf("QR: len=%d, version=%d\n", textLen, qrVersion);

    // Allouer le buffer QR avec la bonne taille
    QRCode qrcode;
    int bufferSize = qrcode_getBufferSize(qrVersion);
    uint8_t* qrcodeData = (uint8_t*)malloc(bufferSize);

    if (!qrcodeData) {
        Serial.println("Erreur: malloc QR échoué");
        gfx->setTextColor(COLOR_RED);
        gfx->setCursor(50, 120);
        gfx->print("Erreur mémoire QR");
        return;
    }

    // Générer le QR code
    int qrResult = qrcode_initText(&qrcode, qrcodeData, qrVersion, ECC_LOW, qrText.c_str());

    if (qrResult != 0) {
        Serial.printf("Erreur QR: %d\n", qrResult);
        free(qrcodeData);
        gfx->setTextColor(COLOR_RED);
        gfx->setCursor(50, 120);
        gfx->print("Invoice trop longue");
        return;
    }

    // Calculer la taille du QR code sur l'écran
    int qrModules = qrcode.size;
    int maxQrSize = 160;  // Taille max en pixels
    int moduleSize = maxQrSize / qrModules;
    if (moduleSize < 1) moduleSize = 1;
    int qrPixelSize = qrModules * moduleSize;

    int qrX = (SCREEN_WIDTH - qrPixelSize) / 2;
    int qrY = 35;

    // Fond blanc avec bordure
    int border = 4;
    gfx->fillRect(qrX - border, qrY - border,
                  qrPixelSize + border * 2, qrPixelSize + border * 2, COLOR_WHITE);

    // Dessiner le QR code
    for (int y = 0; y < qrModules; y++) {
        for (int x = 0; x < qrModules; x++) {
            if (qrcode_getModule(&qrcode, x, y)) {
                gfx->fillRect(qrX + x * moduleSize, qrY + y * moduleSize,
                             moduleSize, moduleSize, COLOR_BLACK);
            }
        }
    }

    // Libérer la mémoire
    free(qrcodeData);

    // Message sous le QR
    gfx->setTextSize(1);
    gfx->setTextColor(COLOR_WHITE);
    int textY = qrY + qrPixelSize + 8;
    gfx->setCursor((SCREEN_WIDTH - 108) / 2, textY);
    gfx->print("Scannez pour payer");

    // Afficher les premiers caractères du BOLT11
    gfx->setTextColor(COLOR_LIGHT_GRAY);
    gfx->setCursor(5, SCREEN_HEIGHT - 30);
    char shortBolt[52];
    strncpy(shortBolt, bolt11, 45);
    shortBolt[45] = '\0';
    strcat(shortBolt, "...");
    gfx->print(shortBolt);

    // Instruction
    gfx->setTextColor(COLOR_ORANGE);
    gfx->setCursor(5, SCREEN_HEIGHT - 15);
    gfx->print("Touchez pour fermer");
}

void Display::drawWrappedText(const char* text, int x, int y, int maxWidth, uint16_t color, int textSize) {
    if (!text || strlen(text) == 0) return;

    gfx->setTextSize(textSize);
    gfx->setTextColor(color);

    int charWidth = 6 * textSize;
    int lineHeight = 8 * textSize + 4;
    int charsPerLine = maxWidth / charWidth;
    if (charsPerLine < 1) charsPerLine = 1;

    // Convertir UTF-8 en ASCII
    char buffer[512];
    utf8ToAscii(buffer, text, sizeof(buffer));

    int currentY = y;
    int pos = 0;
    int len = strlen(buffer);

    while (pos < len && currentY < SCREEN_HEIGHT - lineHeight) {
        int lineEnd = pos + charsPerLine;
        if (lineEnd >= len) {
            lineEnd = len;
        } else {
            // Chercher le dernier espace
            int lastSpace = -1;
            for (int i = lineEnd; i > pos; i--) {
                if (buffer[i] == ' ') {
                    lastSpace = i;
                    break;
                }
            }
            if (lastSpace > pos) {
                lineEnd = lastSpace;
            }
        }

        // Copier la ligne
        char line[64];
        int lineLen = lineEnd - pos;
        if (lineLen > 63) lineLen = 63;
        strncpy(line, buffer + pos, lineLen);
        line[lineLen] = '\0';

        gfx->setCursor(x, currentY);
        gfx->print(line);

        pos = lineEnd;
        if (pos < len && buffer[pos] == ' ') {
            pos++;
        }
        currentY += lineHeight;
    }
}

// ============================================================
// Écrans Mining
// ============================================================

void Display::showMiningMenu() {
    clear();

    // Header
    gfx->fillRect(0, 0, SCREEN_WIDTH, 35, COLOR_ORANGE);
    gfx->setTextSize(2);
    gfx->setTextColor(COLOR_WHITE);
    gfx->setCursor(10, 10);
    gfx->print("MINING");

    // Afficher nombre de mineurs
    int count = miningManager.getMinerCount();
    char countStr[16];
    snprintf(countStr, sizeof(countStr), "%d mineur%s", count, count > 1 ? "s" : "");
    gfx->setCursor(SCREEN_WIDTH - 100, 10);
    gfx->print(countStr);

    // Boutons du menu mining
    // STATS - voir les statistiques agrégées
    drawButton(10, 50, 145, 40, "STATS", COLOR_GREEN, COLOR_WHITE);

    // LISTE - voir la liste des mineurs
    drawButton(165, 50, 145, 40, "LISTE", COLOR_BLUE, COLOR_WHITE);

    // AJOUTER - ajouter un mineur via clavier
    drawButton(10, 100, 145, 40, "AJOUTER", COLOR_GREEN, COLOR_WHITE);

    // REFRESH - rafraîchir les données
    drawButton(165, 100, 145, 40, "REFRESH", COLOR_BLUE, COLOR_WHITE);

    // RETOUR
    drawButton(10, 150, 300, 40, "RETOUR", COLOR_DARK_GRAY, COLOR_WHITE);

    // Stats rapides en bas
    if (count > 0) {
        MiningStats stats = miningManager.getAggregatedStats();
        gfx->setTextSize(1);
        gfx->setTextColor(COLOR_LIGHT_GRAY);
        gfx->setCursor(10, SCREEN_HEIGHT - 30);
        char quickStats[64];
        snprintf(quickStats, sizeof(quickStats), "Total: %s | %.1fW | %.1f°C",
                 miningManager.formatTotalHashrate().c_str(),
                 stats.totalPower, stats.avgTemp);
        gfx->print(quickStats);
    }
}

void Display::showMiningStats() {
    clear();

    // Header
    gfx->fillRect(0, 0, SCREEN_WIDTH, 30, COLOR_ORANGE);
    gfx->setTextSize(2);
    gfx->setTextColor(COLOR_WHITE);
    gfx->setCursor(10, 7);
    gfx->print("STATS MINING");

    int count = miningManager.getMinerCount();
    if (count == 0) {
        drawCenteredText("Aucun mineur", 80, COLOR_LIGHT_GRAY, 2);
        drawCenteredText("configuré", 110, COLOR_LIGHT_GRAY, 2);
        drawCenteredText("Touchez pour fermer", SCREEN_HEIGHT - 20, COLOR_ORANGE, 1);
        return;
    }

    MiningStats stats = miningManager.getAggregatedStats();

    int y = 40;
    gfx->setTextSize(1);

    // Mineurs en ligne
    gfx->setTextColor(COLOR_GREEN);
    gfx->setCursor(10, y);
    char buf[64];
    snprintf(buf, sizeof(buf), "En ligne: %d/%d", stats.onlineCount, stats.minerCount);
    gfx->print(buf);
    y += 18;

    // Hashrate total
    gfx->setTextColor(COLOR_ORANGE);
    gfx->setCursor(10, y);
    snprintf(buf, sizeof(buf), "Hashrate: %s", miningManager.formatTotalHashrate().c_str());
    gfx->print(buf);
    y += 18;

    // Consommation
    gfx->setTextColor(COLOR_WHITE);
    gfx->setCursor(10, y);
    snprintf(buf, sizeof(buf), "Conso: %.1f W", stats.totalPower);
    gfx->print(buf);
    y += 18;

    // Efficacité
    gfx->setCursor(10, y);
    snprintf(buf, sizeof(buf), "Efficacité: %.1f J/TH", stats.avgEfficiency);
    gfx->print(buf);
    y += 18;

    // Température moyenne
    gfx->setCursor(10, y);
    snprintf(buf, sizeof(buf), "Temp moy: %.1f°C", stats.avgTemp);
    gfx->print(buf);
    y += 18;

    // Shares
    gfx->setTextColor(COLOR_GREEN);
    gfx->setCursor(10, y);
    snprintf(buf, sizeof(buf), "Shares: %u acceptés", stats.totalSharesAccepted);
    gfx->print(buf);
    y += 18;

    if (stats.totalSharesRejected > 0) {
        gfx->setTextColor(COLOR_RED);
        gfx->setCursor(10, y);
        float rejectRate = 100.0f * stats.totalSharesRejected /
                          (stats.totalSharesAccepted + stats.totalSharesRejected);
        snprintf(buf, sizeof(buf), "Rejetés: %u (%.1f%%)", stats.totalSharesRejected, rejectRate);
        gfx->print(buf);
    }

    // Instruction
    gfx->setTextColor(COLOR_ORANGE);
    gfx->setCursor(10, SCREEN_HEIGHT - 15);
    gfx->print("Touchez pour fermer");
}

void Display::showMinersList() {
    clear();

    // Header
    gfx->fillRect(0, 0, SCREEN_WIDTH, 30, COLOR_ORANGE);
    gfx->setTextSize(2);
    gfx->setTextColor(COLOR_WHITE);
    gfx->setCursor(10, 7);
    gfx->print("MINEURS");

    int count = miningManager.getMinerCount();
    if (count == 0) {
        drawCenteredText("Aucun mineur", 80, COLOR_LIGHT_GRAY, 2);
        drawCenteredText("Appuyez AJOUTER", 110, COLOR_LIGHT_GRAY, 2);
        drawCenteredText("Touchez pour fermer", SCREEN_HEIGHT - 20, COLOR_ORANGE, 1);
        return;
    }

    int y = 35;
    gfx->setTextSize(1);

    for (int i = 0; i < count && y < SCREEN_HEIGHT - 30; i++) {
        BitaxeMinerInfo* m = miningManager.getMiner(i);
        if (!m) continue;

        // Indicateur de statut
        if (m->isOnline) {
            gfx->fillCircle(15, y + 6, 4, COLOR_GREEN);
        } else {
            gfx->fillCircle(15, y + 6, 4, COLOR_RED);
        }

        // Nom du mineur
        gfx->setTextColor(COLOR_WHITE);
        gfx->setCursor(25, y);
        char line[64];
        if (m->isOnline) {
            snprintf(line, sizeof(line), "%s: %.1f GH/s %.1fW %.0f°C",
                     m->hostname[0] ? m->hostname : m->ip,
                     m->hashrate, m->power, m->tempChip);
        } else {
            snprintf(line, sizeof(line), "%s: HORS LIGNE", m->ip);
        }
        gfx->print(line);

        y += 20;
    }

    // Instruction
    gfx->setTextColor(COLOR_ORANGE);
    gfx->setCursor(10, SCREEN_HEIGHT - 15);
    gfx->print("Touchez pour fermer");
}

void Display::showAddMinerKeyboard() {
    // Cette fonction prépare l'écran pour l'ajout de mineur
    // Le clavier virtuel sera géré par keyboard.cpp
    clear();

    gfx->fillRect(0, 0, SCREEN_WIDTH, 30, COLOR_ORANGE);
    gfx->setTextSize(2);
    gfx->setTextColor(COLOR_WHITE);
    gfx->setCursor(10, 7);
    gfx->print("AJOUTER MINEUR");

    gfx->setTextSize(1);
    gfx->setTextColor(COLOR_LIGHT_GRAY);
    gfx->setCursor(10, 40);
    gfx->print("Entrez l'adresse IP du Bitaxe:");
    gfx->setCursor(10, 55);
    gfx->print("Exemple: 192.168.1.100");
}

// ============================================================
// Feature 2 : Face ₿ animée
// ============================================================

// Variables d'etat internes (static = persistantes entre appels)
static uint8_t  _faceAmp         = 0;
static bool     _faceBlink       = false;
static unsigned long _faceBlinkEnd  = 0;
static unsigned long _lastFaceBlink = 0;
static unsigned long _nextBlinkDelay = 5000;

void Display::drawBitcoinEye(int cx, int cy, int r, bool blink) {
    // Iris orange plein
    gfx->fillCircle(cx, cy, r, COLOR_ORANGE);

    if (blink) {
        // Oeil ferme: trait noir horizontal
        gfx->fillRect(cx - r + 6, cy - 3, 2*r - 12, 6, COLOR_BLACK);
        return;
    }

    // ₿ en blanc: deux demi-cercles (bumps) + tige verticale
    // Bump upper
    gfx->fillCircle(cx + 7, cy - 11, 12, COLOR_WHITE);
    // Bump lower
    gfx->fillCircle(cx + 7, cy + 11, 12, COLOR_WHITE);
    // Couvrir moitie gauche (cree les D-shapes)
    gfx->fillRect(cx - r - 1, cy - r - 1, r + 5, 2*(r + 1) + 1, COLOR_ORANGE);
    // Couvrir la jonction entre les deux bumps
    gfx->fillRect(cx + 4, cy - 3, 20, 6, COLOR_ORANGE);
    // Tige verticale
    gfx->fillRect(cx - 6, cy - 22, 10, 44, COLOR_WHITE);
    // Serifs haut et bas
    gfx->fillRect(cx - 9, cy - 25, 15, 4, COLOR_WHITE);
    gfx->fillRect(cx - 9, cy + 21, 15, 4, COLOR_WHITE);
}

void Display::drawMouth(int cx, int y, uint8_t openness, int8_t smile) {
    if (openness < 8) {
        // Bouche fermee: simple ligne
        gfx->drawLine(cx - 28, y, cx + 28, y, COLOR_WHITE);
        gfx->drawLine(cx - 28, y + 1, cx + 28, y + 1, COLOR_WHITE);
        return;
    }
    // Bouche ouverte: ellipse
    int rx = 30 + (openness * 10) / 255;  // largeur 30..40
    int ry = 4 + (openness * 28) / 255;   // hauteur 4..32
    gfx->fillEllipse(cx, y, rx, ry, COLOR_WHITE);
    // Interieur noir (dents simulees)
    if (ry > 8) {
        gfx->fillEllipse(cx, y, rx - 3, ry - 4, COLOR_BLACK);
        // Ligne de dents blanche centrale
        gfx->drawLine(cx - rx + 5, y, cx + rx - 5, y, COLOR_WHITE);
    }
    (void)smile; // smile non utilise pour l'instant
}

void Display::showFaceAnimated() {
    clear();
    _faceAmp = 0;
    _faceBlink = false;
    _lastFaceBlink = millis();
    _nextBlinkDelay = 4000 + random(3000);

    // Fond noir
    gfx->fillRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, COLOR_BLACK);

    drawBitcoinEye(80, 70, 42, false);
    drawBitcoinEye(240, 70, 42, false);
    drawMouth(160, 150, 0, 0);

    // Texte bas
    gfx->setTextSize(1);
    gfx->setTextColor(COLOR_ORANGE);
    gfx->setCursor(60, 200);
    gfx->print("SATOSHI est pret...");
}

void Display::updateFaceAmplitude(uint8_t amplitude) {
    _faceAmp = amplitude;
    unsigned long now = millis();

    // Gestion clignement
    if (_faceBlink) {
        if (now >= _faceBlinkEnd) {
            _faceBlink = false;
            drawBitcoinEye(80, 70, 42, false);
            drawBitcoinEye(240, 70, 42, false);
        }
    } else if (now - _lastFaceBlink > _nextBlinkDelay) {
        _faceBlink = true;
        _lastFaceBlink = now;
        _faceBlinkEnd = now + 180;
        _nextBlinkDelay = 3000 + random(4000);
        drawBitcoinEye(80, 70, 42, true);
        drawBitcoinEye(240, 70, 42, true);
    }

    // Mettre a jour la bouche
    gfx->fillRect(80, 120, 160, 60, COLOR_BLACK);
    drawMouth(160, 150, amplitude, 0);
}

// ============================================================
// Feature 3 : Dashboard holographique
// ============================================================

void Display::drawSparkline(float* data, int n, int x, int y, int w, int h, uint16_t color) {
    if (!data || n < 2) return;
    float mn = data[0], mx = data[0];
    for (int i = 1; i < n; i++) {
        if (data[i] < mn) mn = data[i];
        if (data[i] > mx) mx = data[i];
    }
    float range = mx - mn;
    if (range < 1.0f) range = 1.0f;

    for (int i = 0; i < n - 1; i++) {
        int x0 = x + (i * w) / (n - 1);
        int x1 = x + ((i + 1) * w) / (n - 1);
        int y0 = y + h - 1 - (int)((data[i]     - mn) / range * (h - 1));
        int y1 = y + h - 1 - (int)((data[i + 1] - mn) / range * (h - 1));
        gfx->drawLine(x0, y0, x1, y1, color);
    }
}

void Display::drawFeeBar(int x, int y, int w, int h, int fee, uint16_t color, const char* label) {
    // Fond sombre
    gfx->fillRect(x, y, w, h, COLOR_DARK_GRAY);
    // Barre proportionnelle (max assume 50 sat/vB)
    int barW = min(w, (fee * w) / 50);
    if (barW > 0) gfx->fillRect(x, y, barW, h, color);
    // Texte
    gfx->setTextSize(1);
    gfx->setTextColor(COLOR_WHITE);
    gfx->setCursor(x + 2, y + h/2 - 4);
    char buf[20];
    snprintf(buf, sizeof(buf), "%s %d", label, fee);
    gfx->print(buf);
}

void Display::drawProgressBar(int x, int y, int w, int h, float pct,
                               uint16_t fillColor, uint16_t bgColor) {
    gfx->fillRect(x, y, w, h, bgColor);
    int filled = (int)(pct * w);
    if (filled > 0) gfx->fillRect(x, y, filled, h, fillColor);
}

void Display::drawFearGreedBar(int x, int y, int w, int h, int value, const char* label) {
    // Gradient rouge->vert en segments
    gfx->fillRect(x, y, w, h, COLOR_DARK_GRAY);
    if (value >= 0 && value <= 100) {
        // Couleur selon valeur
        uint16_t col;
        if (value < 25)      col = 0xF800;  // Rouge
        else if (value < 45) col = 0xFB60;  // Orange
        else if (value < 55) col = 0xFFE0;  // Jaune
        else if (value < 75) col = 0x87E0;  // Vert clair
        else                 col = 0x07E0;  // Vert
        int filled = (value * w) / 100;
        if (filled > 0) gfx->fillRect(x, y, filled, h, col);
    }
    gfx->setTextSize(1);
    gfx->setTextColor(COLOR_WHITE);
    gfx->setCursor(x + 2, y + h/2 - 4);
    gfx->print(label);
}

void Display::drawModeIndicator(int mode) {
    // 3 points en bas (y=232) - 0=ready, 1=dash, 2=face
    int cx[3] = {150, 160, 170};
    int cy = 232;
    for (int i = 0; i < 3; i++) {
        if (i == mode) {
            gfx->fillCircle(cx[i], cy, 3, COLOR_ORANGE);
        } else {
            gfx->fillCircle(cx[i], cy, 3, COLOR_DARK_GRAY);
        }
    }
}

void Display::showDashboard(float price, float pricePct, int blkHeight,
                             int feeEco, int feeMid, int feeFast,
                             unsigned long lastBlockDetectedAt,
                             double hashEH, int fearGreed, const char* fgLabel,
                             float* sparkline, int sparkN) {
    gfx->fillRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, COLOR_BLACK);

    // ── Ligne 1 : prix + bloc (y=0..42) ──
    gfx->fillRect(0, 0, SCREEN_WIDTH, 42, 0x1082);  // Fond tres sombre
    gfx->setTextSize(2);
    gfx->setTextColor(COLOR_ORANGE);
    gfx->setCursor(4, 5);
    gfx->print("B");
    gfx->setTextColor(COLOR_WHITE);
    gfx->setCursor(20, 5);
    char buf[64];
    if (price > 0) {
        snprintf(buf, sizeof(buf), " $%.0f", price);
    } else {
        snprintf(buf, sizeof(buf), " ---");
    }
    gfx->print(buf);

    // Variation %
    gfx->setTextSize(1);
    uint16_t pctColor = (pricePct >= 0) ? COLOR_GREEN : COLOR_RED;
    gfx->setTextColor(pctColor);
    gfx->setCursor(140, 8);
    snprintf(buf, sizeof(buf), "%.1f%%", pricePct);
    gfx->print(buf);

    // Bloc
    gfx->setTextColor(COLOR_LIGHT_GRAY);
    gfx->setCursor(195, 8);
    snprintf(buf, sizeof(buf), "#%d", blkHeight);
    gfx->print(buf);

    // Ligne separatrice
    gfx->drawLine(0, 42, SCREEN_WIDTH, 42, COLOR_DARK_GRAY);

    // ── Ligne 2 : Sparkline (y=43..105) ──
    gfx->fillRect(0, 43, SCREEN_WIDTH, 63, COLOR_BLACK);
    if (sparkN > 1) {
        float* sp = sparkline;
        drawSparkline(sp, sparkN, 5, 45, SCREEN_WIDTH - 10, 58, COLOR_ORANGE);
        // Labels min/max
        float mn = sparkline[0], mx = sparkline[0];
        for (int i = 1; i < sparkN; i++) {
            if (sparkline[i] < mn) mn = sparkline[i];
            if (sparkline[i] > mx) mx = sparkline[i];
        }
        gfx->setTextSize(1);
        gfx->setTextColor(COLOR_LIGHT_GRAY);
        gfx->setCursor(5, 97);
        snprintf(buf, sizeof(buf), "$%.0f", mn);
        gfx->print(buf);
        gfx->setCursor(SCREEN_WIDTH - 55, 45);
        snprintf(buf, sizeof(buf), "$%.0f", mx);
        gfx->print(buf);
    }
    gfx->drawLine(0, 105, SCREEN_WIDTH, 105, COLOR_DARK_GRAY);

    // ── Ligne 3 : Fees (y=106..145) ──
    int barH = 16;
    int barW = (SCREEN_WIDTH - 20) / 3;
    drawFeeBar(5,            108, barW, barH, feeEco,  0x4E73, "eco");
    drawFeeBar(10 + barW,    108, barW, barH, feeMid,  0xFD20, "mid");
    drawFeeBar(15 + barW*2,  108, barW, barH, feeFast, 0xF800, "fast");
    gfx->drawLine(0, 145, SCREEN_WIDTH, 145, COLOR_DARK_GRAY);

    // ── Ligne 4 : Countdown bloc (y=146..185) ──
    long eta = 0;
    if (lastBlockDetectedAt > 0) {
        long elapsed = (millis() - lastBlockDetectedAt) / 1000;
        eta = 600 - elapsed;
        if (eta < 0) eta = 0;
    }
    gfx->fillRect(0, 146, SCREEN_WIDTH, 40, COLOR_BLACK);
    gfx->setTextSize(1);
    gfx->setTextColor(COLOR_LIGHT_GRAY);
    gfx->setCursor(5, 150);
    gfx->print("PROCHAIN BLOC");
    float etaPct = (lastBlockDetectedAt > 0) ?
        min(1.0f, (float)(millis() - lastBlockDetectedAt) / 600000.0f) : 0.0f;
    drawProgressBar(5, 162, SCREEN_WIDTH - 10, 12, etaPct, COLOR_ORANGE, COLOR_DARK_GRAY);
    gfx->setTextColor(COLOR_WHITE);
    gfx->setCursor(SCREEN_WIDTH - 60, 150);
    if (eta > 0) {
        snprintf(buf, sizeof(buf), "~%ldmin", eta / 60);
    } else {
        snprintf(buf, sizeof(buf), "en cours");
    }
    gfx->print(buf);
    gfx->drawLine(0, 185, SCREEN_WIDTH, 185, COLOR_DARK_GRAY);

    // ── Ligne 5 : Hashrate + F&G (y=186..225) ──
    gfx->fillRect(0, 186, SCREEN_WIDTH, 40, COLOR_BLACK);
    gfx->setTextSize(1);
    gfx->setTextColor(COLOR_LIGHT_GRAY);
    gfx->setCursor(5, 190);
    snprintf(buf, sizeof(buf), "HASH %.0f EH", hashEH);
    gfx->print(buf);

    // Barre F&G
    if (fearGreed >= 0) {
        drawFearGreedBar(160, 187, 155, 16, fearGreed, fgLabel);
        gfx->setTextColor(COLOR_WHITE);
        gfx->setCursor(SCREEN_WIDTH - 28, 205);
        snprintf(buf, sizeof(buf), "%d", fearGreed);
        gfx->print(buf);
    }

    // Indicateur de mode (3 points bas)
    drawModeIndicator(1);  // mode dash
}
