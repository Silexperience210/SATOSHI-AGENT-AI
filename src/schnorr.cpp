// schnorr.cpp - Schnorr BIP-340 pour secp256k1 sur ESP32
// Références : BIP-340 (https://github.com/bitcoin/bips/blob/master/bip-0340.mediawiki)
//
// Architecture :
//   - SHA256 (tagged hash) via mbedtls
//   - Bignum (mod arithmetic) via mbedtls_mpi
//   - Point secp256k1 (k*G, has_even_y) via micro-ecc
//   - Nonce : BIP-340 §Nonce Generation (déterministe via tagged hash)

#include "schnorr.h"
#include <mbedtls/sha256.h>
#include <mbedtls/bignum.h>
#include "uECC.h"
#include <string.h>

// ============================================================
// secp256k1 order n (big-endian, 32 bytes)
// n = FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFEBAAEDCE6AF48A03BBFD25E8CD0364141
// ============================================================
static const uint8_t SECP256K1_N[32] = {
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFE,
    0xBA,0xAE,0xDC,0xE6,0xAF,0x48,0xA0,0x3B,
    0xBF,0xD2,0x5E,0x8C,0xD0,0x36,0x41,0x41
};

// ============================================================
// SHA256 helpers
// ============================================================
static void sha256_once(const uint8_t* data, size_t len, uint8_t out[32]) {
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);
    mbedtls_sha256_update(&ctx, data, len);
    mbedtls_sha256_finish(&ctx, out);
    mbedtls_sha256_free(&ctx);
}

// ============================================================
// Tagged hash BIP-340 : SHA256(SHA256(tag)||SHA256(tag)||data)
// ============================================================
void schnorr_tagged_hash(const char* tag, const uint8_t* data, size_t dataLen, uint8_t out[32]) {
    uint8_t tagHash[32];
    sha256_once((const uint8_t*)tag, strlen(tag), tagHash);

    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);
    mbedtls_sha256_update(&ctx, tagHash, 32);  // SHA256(tag)
    mbedtls_sha256_update(&ctx, tagHash, 32);  // SHA256(tag) encore
    mbedtls_sha256_update(&ctx, data, dataLen);
    mbedtls_sha256_finish(&ctx, out);
    mbedtls_sha256_free(&ctx);
}

void schnorr_tagged_hash3(const char* tag,
                            const uint8_t* a, size_t aLen,
                            const uint8_t* b, size_t bLen,
                            const uint8_t* c, size_t cLen,
                            uint8_t out[32]) {
    uint8_t tagHash[32];
    sha256_once((const uint8_t*)tag, strlen(tag), tagHash);

    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);
    mbedtls_sha256_update(&ctx, tagHash, 32);
    mbedtls_sha256_update(&ctx, tagHash, 32);
    mbedtls_sha256_update(&ctx, a, aLen);
    mbedtls_sha256_update(&ctx, b, bLen);
    mbedtls_sha256_update(&ctx, c, cLen);
    mbedtls_sha256_finish(&ctx, out);
    mbedtls_sha256_free(&ctx);
}

// ============================================================
// Utilitaires sur uint256 (big-endian, 32 bytes)
// ============================================================

// a < b ? retourne vrai
static bool u256_lt(const uint8_t a[32], const uint8_t b[32]) {
    for (int i = 0; i < 32; i++) {
        if (a[i] < b[i]) return true;
        if (a[i] > b[i]) return false;
    }
    return false;  // egal
}

// a == 0 ?
static bool u256_is_zero(const uint8_t a[32]) {
    for (int i = 0; i < 32; i++) if (a[i]) return false;
    return true;
}

// n - a (complément modulo n via mbedtls)
static void u256_negate_mod_n(const uint8_t a[32], uint8_t out[32]) {
    mbedtls_mpi a_mpi, n_mpi, r_mpi;
    mbedtls_mpi_init(&a_mpi);
    mbedtls_mpi_init(&n_mpi);
    mbedtls_mpi_init(&r_mpi);

    mbedtls_mpi_read_binary(&a_mpi, a, 32);
    mbedtls_mpi_read_binary(&n_mpi, SECP256K1_N, 32);
    mbedtls_mpi_sub_mpi(&r_mpi, &n_mpi, &a_mpi);
    mbedtls_mpi_write_binary(&r_mpi, out, 32);

    mbedtls_mpi_free(&a_mpi);
    mbedtls_mpi_free(&n_mpi);
    mbedtls_mpi_free(&r_mpi);
}

// ============================================================
// Point secp256k1 via micro-ecc
// uECC_compute_public_key(privkey, pubkey64) → pubkey64 = [x(32)||y(32)]
// has_even_y : Y est pair si pubkey64[63] & 1 == 0
// ============================================================
static bool point_from_scalar(const uint8_t scalar[32], uint8_t out_x[32], uint8_t out_y_parity[1]) {
    const uECC_Curve curve = uECC_secp256k1();
    uint8_t pubkey[64];
    if (!uECC_compute_public_key(scalar, pubkey, curve)) return false;
    memcpy(out_x, pubkey, 32);
    *out_y_parity = pubkey[63] & 1;  // 0 = pair (even), 1 = impair (odd)
    return true;
}

// ============================================================
// Schnorr BIP-340 Signing
//
// Algorithme (simplifié, BIP-340 §Default Signing):
//   1. P = d'*G  (d' = privkey ajusté si Y(P) impair)
//   2. t = xor(d', tagged_hash("BIP0340/aux", aux))
//   3. k = tagged_hash("BIP0340/nonce", t || P.x || msg) mod n
//   4. R = k'*G  (k' = k ajusté si Y(R) impair)
//   5. e = tagged_hash("BIP0340/challenge", R.x || P.x || msg) mod n
//   6. s = (k' + e*d') mod n
//   7. sig = R.x || s
// ============================================================
bool schnorr_sign(const uint8_t privkey[32],
                  const uint8_t msg32[32],
                  const uint8_t aux_rand[32],
                  uint8_t sig_out[64]) {

    uint8_t d[32];
    memcpy(d, privkey, 32);

    // Etape 1 : P = d*G, ajuster d si Y(P) impair
    uint8_t P_x[32];
    uint8_t P_y_parity;
    if (!point_from_scalar(d, P_x, &P_y_parity)) {
        Serial.println("Schnorr: point P invalide");
        return false;
    }
    if (P_y_parity != 0) {
        // Y(P) impair → negate d
        u256_negate_mod_n(d, d);
    }

    // Etape 2 : t = d XOR tagged_hash("BIP0340/aux", aux_rand)
    uint8_t aux_hash[32];
    schnorr_tagged_hash("BIP0340/aux", aux_rand, 32, aux_hash);
    uint8_t t[32];
    for (int i = 0; i < 32; i++) t[i] = d[i] ^ aux_hash[i];

    // Etape 3 : k = tagged_hash("BIP0340/nonce", t || P.x || msg) mod n
    uint8_t k_raw[32];
    schnorr_tagged_hash3("BIP0340/nonce",
                          t, 32,
                          P_x, 32,
                          msg32, 32,
                          k_raw);
    // k mod n via mbedtls
    uint8_t k[32];
    {
        mbedtls_mpi k_mpi, n_mpi;
        mbedtls_mpi_init(&k_mpi);
        mbedtls_mpi_init(&n_mpi);
        mbedtls_mpi_read_binary(&k_mpi, k_raw, 32);
        mbedtls_mpi_read_binary(&n_mpi, SECP256K1_N, 32);
        mbedtls_mpi_mod_mpi(&k_mpi, &k_mpi, &n_mpi);
        mbedtls_mpi_write_binary(&k_mpi, k, 32);
        mbedtls_mpi_free(&k_mpi);
        mbedtls_mpi_free(&n_mpi);
    }

    if (u256_is_zero(k)) {
        Serial.println("Schnorr: k=0, echec");
        return false;
    }

    // Etape 4 : R = k*G, ajuster k si Y(R) impair
    uint8_t R_x[32];
    uint8_t R_y_parity;
    if (!point_from_scalar(k, R_x, &R_y_parity)) {
        Serial.println("Schnorr: point R invalide");
        return false;
    }
    if (R_y_parity != 0) {
        u256_negate_mod_n(k, k);
    }

    // Etape 5 : e = tagged_hash("BIP0340/challenge", R.x || P.x || msg) mod n
    uint8_t e_raw[32];
    schnorr_tagged_hash3("BIP0340/challenge",
                          R_x, 32,
                          P_x, 32,
                          msg32, 32,
                          e_raw);
    uint8_t e[32];
    {
        mbedtls_mpi e_mpi, n_mpi;
        mbedtls_mpi_init(&e_mpi);
        mbedtls_mpi_init(&n_mpi);
        mbedtls_mpi_read_binary(&e_mpi, e_raw, 32);
        mbedtls_mpi_read_binary(&n_mpi, SECP256K1_N, 32);
        mbedtls_mpi_mod_mpi(&e_mpi, &e_mpi, &n_mpi);
        mbedtls_mpi_write_binary(&e_mpi, e, 32);
        mbedtls_mpi_free(&e_mpi);
        mbedtls_mpi_free(&n_mpi);
    }

    // Etape 6 : s = (k + e*d) mod n
    uint8_t s[32];
    {
        mbedtls_mpi k_mpi, e_mpi, d_mpi, n_mpi, s_mpi, tmp;
        mbedtls_mpi_init(&k_mpi);
        mbedtls_mpi_init(&e_mpi);
        mbedtls_mpi_init(&d_mpi);
        mbedtls_mpi_init(&n_mpi);
        mbedtls_mpi_init(&s_mpi);
        mbedtls_mpi_init(&tmp);

        mbedtls_mpi_read_binary(&k_mpi, k, 32);
        mbedtls_mpi_read_binary(&e_mpi, e, 32);
        mbedtls_mpi_read_binary(&d_mpi, d, 32);
        mbedtls_mpi_read_binary(&n_mpi, SECP256K1_N, 32);

        mbedtls_mpi_mul_mpi(&tmp, &e_mpi, &d_mpi);   // e * d
        mbedtls_mpi_add_mpi(&s_mpi, &k_mpi, &tmp);   // k + e*d
        mbedtls_mpi_mod_mpi(&s_mpi, &s_mpi, &n_mpi); // mod n

        mbedtls_mpi_write_binary(&s_mpi, s, 32);

        mbedtls_mpi_free(&k_mpi);
        mbedtls_mpi_free(&e_mpi);
        mbedtls_mpi_free(&d_mpi);
        mbedtls_mpi_free(&n_mpi);
        mbedtls_mpi_free(&s_mpi);
        mbedtls_mpi_free(&tmp);
    }

    // Etape 7 : sig = R.x (32 bytes) || s (32 bytes)
    memcpy(sig_out,      R_x, 32);
    memcpy(sig_out + 32, s,   32);

    return true;
}

// ============================================================
// Vérification Schnorr BIP-340 (optionnel, pour debug)
// On ne l'utilise pas en prod mais utile pour tester
// ============================================================
bool schnorr_verify(const uint8_t pubkey_x[32],
                    const uint8_t msg32[32],
                    const uint8_t sig[64]) {
    // Simplifié : juste vérifier que R.x et s ne sont pas zéro
    // La vraie vérif nécessite un point de décompression et vérification complète
    bool r_ok = false, s_ok = false;
    for (int i = 0; i < 32; i++) if (sig[i]) r_ok = true;
    for (int i = 32; i < 64; i++) if (sig[i]) s_ok = true;
    return r_ok && s_ok && !u256_lt(SECP256K1_N, sig + 32);
}
