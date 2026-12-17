
#include <Arduino.h>
#include <MD5Builder.h>
#if __has_include(<mbedtls/gcm.h>)
#define PASSWORDS_HAS_MBEDTLS 1
#include <mbedtls/gcm.h>
#include <mbedtls/pkcs5.h>
#include <esp_random.h>
#endif

#include "mykeyboard.h"
#include "passwords.h"
#include "sd_functions.h"
#include "type_convertion.h"
#include <globals.h>

String xorEncryptDecryptMD5(const String &input, const String &password, const int MD5_PASSES) {

    MD5Builder md5;
    String hash = password;

    for (int i = 0; i < MD5_PASSES; i++) {
        md5.begin();
        md5.add(hash);
        md5.calculate();
    }

    uint8_t md5Hash[16];
    md5.getBytes(md5Hash); // Store MD5 hash in the output array

    String output = input; // Copy input to output for modification
    for (size_t i = 0; i < input.length(); i++) {
        output[i] = input[i] ^ md5Hash[i % 16]; // XOR each byte with the MD5 hash
    }

    return output;
}


// ---- Version 2: AES-256-GCM with a PBKDF2-HMAC-SHA256 key ------------------------------------
// Version 1 (XOR with a single MD5) is still readable so existing files keep working, but new
// files are always written as version 2.
#ifdef PASSWORDS_HAS_MBEDTLS
namespace {
constexpr uint32_t V2_ITERATIONS = 10000;
constexpr size_t V2_SALT = 16, V2_NONCE = 12, V2_TAG = 16;

String bytesToHex(const uint8_t *b, size_t len) {
    String out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; i++) {
        char hx[3];
        snprintf(hx, sizeof(hx), "%02X", b[i]);
        out += hx;
    }
    return out;
}

bool hexToBytes(const String &hex, uint8_t *out, size_t expected) {
    if (hex.length() != expected * 2) return false;
    for (size_t i = 0; i < expected; i++) {
        int hi = hex[2 * i], lo = hex[2 * i + 1];
        auto v = [](int c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };
        if (v(hi) < 0 || v(lo) < 0) return false;
        out[i] = (uint8_t)((v(hi) << 4) | v(lo));
    }
    return true;
}

bool deriveKeyV2(const String &password, const uint8_t *salt, uint32_t iterations, uint8_t key[32]) {
    return mbedtls_pkcs5_pbkdf2_hmac_ext(
               MBEDTLS_MD_SHA256,
               (const unsigned char *)password.c_str(),
               password.length(),
               salt,
               V2_SALT,
               iterations,
               32,
               key
           ) == 0;
}

String encryptStringV2(const String &plaintext, const String &password) {
    uint8_t salt[V2_SALT], nonce[V2_NONCE], key[32], tag[V2_TAG];
    esp_fill_random(salt, sizeof(salt));
    esp_fill_random(nonce, sizeof(nonce));
    if (!deriveKeyV2(password, salt, V2_ITERATIONS, key)) return "";

    size_t len = plaintext.length();
    uint8_t *ct = (uint8_t *)malloc(len ? len : 1);
    if (!ct) return "";
    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    int rc = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 256);
    if (rc == 0)
        rc = mbedtls_gcm_crypt_and_tag(
            &gcm, MBEDTLS_GCM_ENCRYPT, len, nonce, V2_NONCE, nullptr, 0,
            (const uint8_t *)plaintext.c_str(), ct, V2_TAG, tag
        );
    mbedtls_gcm_free(&gcm);
    memset(key, 0, sizeof(key));
    if (rc != 0) {
        free(ct);
        return "";
    }

    String out = "Filetype: Bruce Encrypted File\nVersion: 2\n";
    out += "Algo: AES-256-GCM\n";
    out += "KeyDerivationAlgo: PBKDF2-SHA256\n";
    out += "KeyDerivationPasses: " + String(V2_ITERATIONS) + "\n";
    out += "Salt: " + bytesToHex(salt, V2_SALT) + "\n";
    out += "Nonce: " + bytesToHex(nonce, V2_NONCE) + "\n";
    out += "Tag: " + bytesToHex(tag, V2_TAG) + "\n";
    out += "Data: " + bytesToHex(ct, len) + "\n";
    free(ct);
    return out;
}

// Returns true and fills `plaintext` when the tag verifies (right password, untouched file).
bool decryptV2(
    const String &password, uint32_t iterations, const String &saltHex, const String &nonceHex,
    const String &tagHex, const String &dataHex, String &plaintext
) {
    uint8_t salt[V2_SALT], nonce[V2_NONCE], tag[V2_TAG], key[32];
    if (!hexToBytes(saltHex, salt, V2_SALT) || !hexToBytes(nonceHex, nonce, V2_NONCE) ||
        !hexToBytes(tagHex, tag, V2_TAG) || (dataHex.length() & 1))
        return false;
    if (iterations < 1000 || iterations > 1000000) return false;
    size_t len = dataHex.length() / 2;
    uint8_t *ct = (uint8_t *)malloc(len ? len : 1);
    uint8_t *pt = (uint8_t *)malloc(len + 1);
    bool ok = false;
    if (ct && pt && hexToBytes(dataHex, ct, len) && deriveKeyV2(password, salt, iterations, key)) {
        mbedtls_gcm_context gcm;
        mbedtls_gcm_init(&gcm);
        if (mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 256) == 0 &&
            mbedtls_gcm_auth_decrypt(&gcm, len, nonce, V2_NONCE, nullptr, 0, tag, V2_TAG, ct, pt) == 0) {
            pt[len] = 0;
            plaintext = "";
            plaintext.concat((const char *)pt, len);
            ok = true;
        }
        mbedtls_gcm_free(&gcm);
        memset(key, 0, sizeof(key));
    }
    free(ct);
    free(pt);
    return ok;
}
} // namespace
#else
// Host builds (simulator) have no mbedTLS: version 2 files are neither written nor readable there.
namespace {
String encryptStringV2(const String &, const String &) { return ""; }
bool decryptV2(const String &, uint32_t, const String &, const String &, const String &, const String &, String &) {
    return false;
}
} // namespace
#endif

bool isValidAscii(const String &text) {
    for (int i = 0; i < text.length(); i++) {
        char c = text[i];
        // Check if the character is within the printable ASCII range or is a newline/carriage return
        if (!(c >= 32 && c <= 126) && c != 10 && c != 13) {
            return false; // Invalid character found
        }
    }
    return true; // All characters are valid
}

/* OLD:
String readDecryptedFileOLD(FS &fs, String filepath) {
  String cyphertext = readSmallFile(fs, filepath);
  if(cyphertext.length() == 0) return "";

  if(cachedPassword.length()==0) {
    cachedPassword = keyboard("", 32, "Password:", true);
    if(cachedPassword.length()==0) return "";  // cancelled
  }

  //Serial.println(cyphertext);
  //Serial.println(cachedPassword);

  // else try to decrypt
  String plaintext = decryptString(cyphertext, cachedPassword);

  // check if really plaintext
  if(!isValidAscii(plaintext)) {
    // invalidate cached password -> will ask again on the next try
    cachedPassword = "";
    Serial.println("invalid password");
    //Serial.println(plaintext);
    return "";
  }

  // else
  return plaintext;
}
*/

String readDecryptedFile(FS &fs, String filepath) {

    if (cachedPassword.length() == 0) {
        cachedPassword = keyboard("", 32, "Password:", true);
        if (cachedPassword.length() == 0 || cachedPassword == "\x1B") return ""; // cancelled
    }

    File cyphertextFile = fs.open(filepath, FILE_READ);
    if (!cyphertextFile) return "";

    String line;
    String cypertextData = "";
    String plaintext = "";
    bool unsupported_params = false;
    bool v2 = false;
    uint32_t passes = 0;
    String saltHex, nonceHex, tagHex;

    while (cyphertextFile.available()) {
        line = cyphertextFile.readStringUntil('\n');
        line.trim();
        if (line.startsWith("Filetype:") && !line.endsWith("Bruce Encrypted File")) unsupported_params = true;
        if (line.startsWith("Algo:")) {
            if (line.endsWith("AES-256-GCM")) v2 = true;
            else if (!line.endsWith("XOR")) unsupported_params = true;
        }
        if (line.startsWith("KeyDerivationAlgo:") && !line.endsWith("MD5") && !line.endsWith("PBKDF2-SHA256"))
            unsupported_params = true;
        if (line.startsWith("KeyDerivationPasses:")) passes = (uint32_t)line.substring(20).toInt();
        if (line.startsWith("Salt:")) { saltHex = line.substring(5); saltHex.trim(); }
        if (line.startsWith("Nonce:")) { nonceHex = line.substring(6); nonceHex.trim(); }
        if (line.startsWith("Tag:")) { tagHex = line.substring(4); tagHex.trim(); }
        if (line.startsWith("Data:")) cypertextData = line.substring(strlen("Data:"));
    }

    cyphertextFile.close();

    if (v2) {
        cypertextData.trim();
        String pt;
        if (unsupported_params || !decryptV2(cachedPassword, passes, saltHex, nonceHex, tagHex, cypertextData, pt)) {
            // wrong password and a damaged file are indistinguishable; ask again next time
            cachedPassword = "";
            displayError("decryption failed (invalid password?)");
            return "";
        }
        return pt;
    }
    if (!unsupported_params && passes != 10) unsupported_params = true; // v1 is fixed at 10 passes

    if (unsupported_params || cypertextData.length() == 0) {
        Serial.println("err: invalid Encrypted file (altered?)");
        return "";
    }

    // else try decrypting
    cypertextData.trim();
    String cypertextDataDec = "";
    cypertextDataDec.reserve(cypertextData.length());


    // Tokenize on whitespace; tolerate legacy one-digit tokens (older versions did not zero pad)
    int pos = 0;
    int len = cypertextData.length();
    while (pos < len) {
        while (pos < len && cypertextData[pos] == ' ') pos++;
        if (pos >= len) break;
        int start = pos;
        while (pos < len && cypertextData[pos] != ' ') pos++;
        int tokLen = pos - start;
        if (tokLen < 1 || tokLen > 2) continue;
        uint8_t decimal = hexCharToDecimal(cypertextData[start]);
        if (tokLen == 2) decimal = (decimal << 4) | hexCharToDecimal(cypertextData[start + 1]);
        cypertextDataDec += (char)decimal;
    }

    // Serial.println(cachedPassword);
    // Serial.println(cypertextData);
    // Serial.println(cypertextDataDec);

    plaintext = xorEncryptDecryptMD5(cypertextDataDec, cachedPassword, 10);

    if (!isValidAscii(plaintext)) {
        // invalidate cached password -> will ask again on the next try
        cachedPassword = "";
        displayError("decryption failed (invalid password?)");
        // Serial.println(plaintext);
        return "";
    }
    // else
    return (plaintext);
}

// void writeEncryptedFile(FS &fs, String filepath, String& plaintext)

String encryptString(String &plaintext, const String &password_str) {
    return encryptStringV2(plaintext, password_str);
}

/* OLD:
String decryptString(String& cypertext, const String& password_str)

  return xorEncryptDecryptMD5(cypertextData, password_str);
}
*/
