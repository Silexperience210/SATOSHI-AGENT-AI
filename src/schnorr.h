// schnorr.h - Schnorr BIP-340 signing pour secp256k1
// Utilise mbedtls bignum (disponible sur ESP32 Arduino) + micro-ecc pour les points
#ifndef SCHNORR_H
#define SCHNORR_H

#include <Arduino.h>
#include <stdint.h>
#include <stddef.h>

// Signer un message de 32 bytes (hash) avec une clé privée secp256k1
// Retourne true si succès, sig_out = 64 bytes (R.x || s)
bool schnorr_sign(const uint8_t privkey[32],
                  const uint8_t msg32[32],
                  const uint8_t aux_rand[32],
                  uint8_t sig_out[64]);

// Verifier une signature Schnorr BIP-340
// pubkey_x = 32 bytes (x-only pubkey), msg32 = 32 bytes, sig = 64 bytes
bool schnorr_verify(const uint8_t pubkey_x[32],
                    const uint8_t msg32[32],
                    const uint8_t sig[64]);

// Tagged hash BIP-340: SHA256(SHA256(tag) || SHA256(tag) || data)
void schnorr_tagged_hash(const char* tag,
                          const uint8_t* data, size_t dataLen,
                          uint8_t out[32]);

// Concatenation pour tagged_hash avec plusieurs buffers
void schnorr_tagged_hash3(const char* tag,
                            const uint8_t* a, size_t aLen,
                            const uint8_t* b, size_t bLen,
                            const uint8_t* c, size_t cLen,
                            uint8_t out[32]);

#endif
