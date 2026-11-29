#include "auth/unoauth_crypto.hxx"

#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>

#include <algorithm>
#include <cstring>
#include <ctime>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#pragma comment(lib, "bcrypt.lib")

namespace loader::auth::crypto
{
namespace
{

using Bytes = std::vector<std::uint8_t>;
void closeAlgorithm(void* handle)
{
    if (handle)
        BCryptCloseAlgorithmProvider(static_cast<BCRYPT_ALG_HANDLE>(handle), 0);
}

using AlgHandle = std::unique_ptr<void, decltype(&closeAlgorithm)>;
using KeyHandle = std::unique_ptr<void, decltype(&BCryptDestroyKey)>;
using HashHandle = std::unique_ptr<void, decltype(&BCryptDestroyHash)>;

void requireNt(NTSTATUS status, const char* message)
{
    if (status < 0)
        throw std::runtime_error(message);
}

void requireWin(BOOL result, const char* message)
{
    if (!result)
        throw std::runtime_error(message);
}

std::string base64Encode(const Bytes& bytes)
{
    DWORD size = 0;
    if (bytes.empty())
        return {};
    requireWin(CryptBinaryToStringA(bytes.data(), static_cast<DWORD>(bytes.size()),
                                    CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &size),
               "Base64 size calculation failed");
    std::string out(size, '\0');
    requireWin(CryptBinaryToStringA(bytes.data(), static_cast<DWORD>(bytes.size()),
                                    CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, out.data(), &size),
               "Base64 encoding failed");
    out.resize(size);
    if (!out.empty() && out.back() == '\0')
        out.pop_back();
    return out;
}

Bytes base64Decode(std::string_view text)
{
    DWORD size = 0;
    requireWin(CryptStringToBinaryA(text.data(), static_cast<DWORD>(text.size()), CRYPT_STRING_BASE64,
                                    nullptr, &size, nullptr, nullptr),
               "Base64 size decoding failed");
    Bytes out(size);
    requireWin(CryptStringToBinaryA(text.data(), static_cast<DWORD>(text.size()), CRYPT_STRING_BASE64,
                                    out.data(), &size, nullptr, nullptr),
               "Base64 decoding failed");
    out.resize(size);
    return out;
}

std::string hexEncode(const Bytes& bytes)
{
    static constexpr char digits[] = "0123456789abcdef";
    std::string out(bytes.size() * 2, '0');
    for (std::size_t i = 0; i < bytes.size(); ++i)
    {
        out[2 * i] = digits[bytes[i] >> 4];
        out[2 * i + 1] = digits[bytes[i] & 0x0f];
    }
    return out;
}

Bytes hexDecode(std::string_view text)
{
    if (text.size() % 2 != 0)
        throw std::runtime_error("Invalid hexadecimal value");
    const auto digit = [](char c) -> std::uint8_t
    {
        if (c >= '0' && c <= '9') return static_cast<std::uint8_t>(c - '0');
        if (c >= 'a' && c <= 'f') return static_cast<std::uint8_t>(c - 'a' + 10);
        if (c >= 'A' && c <= 'F') return static_cast<std::uint8_t>(c - 'A' + 10);
        throw std::runtime_error("Invalid hexadecimal digit");
    };
    Bytes out(text.size() / 2);
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i] = static_cast<std::uint8_t>((digit(text[i * 2]) << 4) | digit(text[i * 2 + 1]));
    return out;
}

struct DerItem
{
    std::uint8_t tag;
    std::size_t content;
    std::size_t size;
    std::size_t next;
};

DerItem readDer(const Bytes& data, std::size_t offset)
{
    if (offset + 2 > data.size())
        throw std::runtime_error("Truncated DER value");
    const std::uint8_t tag = data[offset++];
    std::size_t size = data[offset++];
    if ((size & 0x80) != 0)
    {
        const std::size_t lengthBytes = size & 0x7f;
        if (lengthBytes == 0 || lengthBytes > sizeof(std::size_t) || offset + lengthBytes > data.size())
            throw std::runtime_error("Invalid DER length");
        size = 0;
        for (std::size_t i = 0; i < lengthBytes; ++i)
            size = (size << 8) | data[offset++];
    }
    if (offset + size > data.size())
        throw std::runtime_error("Truncated DER content");
    return {tag, offset, size, offset + size};
}

Bytes derFromPem(std::string_view pem)
{
    const auto begin = pem.find("-----BEGIN PUBLIC KEY-----");
    const auto end = pem.find("-----END PUBLIC KEY-----");
    if (begin == std::string_view::npos || end == std::string_view::npos || end <= begin)
        throw std::runtime_error("Invalid RSA public key PEM");
    std::string encoded;
    for (char c : pem.substr(begin + 26, end - (begin + 26)))
        if (c != '\r' && c != '\n' && c != ' ' && c != '\t') encoded.push_back(c);
    return base64Decode(encoded);
}

Bytes rsaPublicBlob(std::string_view pem)
{
    const Bytes der = derFromPem(pem);
    const DerItem outer = readDer(der, 0);
    const DerItem algorithm = readDer(der, outer.content);
    const DerItem bitString = readDer(der, algorithm.next);
    if (outer.tag != 0x30 || algorithm.tag != 0x30 || bitString.tag != 0x03 || bitString.size < 2 || der[bitString.content] != 0)
        throw std::runtime_error("Invalid RSA SubjectPublicKeyInfo");
    const std::size_t sequenceOffset = bitString.content + 1;
    const DerItem rsaSequence = readDer(der, sequenceOffset);
    const DerItem modulusItem = readDer(der, rsaSequence.content);
    const DerItem exponentItem = readDer(der, modulusItem.next);
    if (rsaSequence.tag != 0x30 || modulusItem.tag != 0x02 || exponentItem.tag != 0x02)
        throw std::runtime_error("Invalid RSA public key parameters");
    auto stripZero = [&](DerItem item)
    {
        std::size_t start = item.content;
        std::size_t size = item.size;
        while (size > 1 && der[start] == 0)
        {
            ++start;
            --size;
        }
        return std::pair{start, size};
    };
    const auto [modStart, modSize] = stripZero(modulusItem);
    const auto [expStart, expSize] = stripZero(exponentItem);
    if (modSize > 512 || expSize > 8)
        throw std::runtime_error("RSA public key size is unsupported");

    BCRYPT_RSAKEY_BLOB header{};
    header.Magic = BCRYPT_RSAPUBLIC_MAGIC;
    header.BitLength = static_cast<ULONG>(modSize * 8);
    while (modSize > 1 && der[modStart] == 0)
        throw std::runtime_error("Invalid RSA modulus encoding");
    header.cbPublicExp = static_cast<ULONG>(expSize);
    header.cbModulus = static_cast<ULONG>(modSize);
    Bytes blob(sizeof(header) + expSize + modSize);
    std::memcpy(blob.data(), &header, sizeof(header));
    auto* exponent = blob.data() + sizeof(header);
    auto* modulus = exponent + expSize;
    std::copy_n(der.begin() + static_cast<std::ptrdiff_t>(expStart), expSize, exponent);
    std::copy_n(der.begin() + static_cast<std::ptrdiff_t>(modStart), modSize, modulus);
    return blob;
}

Bytes derLength(std::size_t length)
{
    Bytes out;
    if (length < 128)
    {
        out.push_back(static_cast<std::uint8_t>(length));
        return out;
    }
    Bytes encoded;
    while (length)
    {
        encoded.push_back(static_cast<std::uint8_t>(length & 0xff));
        length >>= 8;
    }
    out.push_back(static_cast<std::uint8_t>(0x80 | encoded.size()));
    out.insert(out.end(), encoded.rbegin(), encoded.rend());
    return out;
}

Bytes derWrap(std::uint8_t tag, const Bytes& value)
{
    Bytes out{tag};
    const Bytes length = derLength(value.size());
    out.insert(out.end(), length.begin(), length.end());
    out.insert(out.end(), value.begin(), value.end());
    return out;
}

Bytes derInteger(Bytes value)
{
    const auto firstNonZero = std::find_if(value.begin(), value.end(), [](std::uint8_t byte) { return byte != 0; });
    value.erase(value.begin(), firstNonZero);
    if (value.empty())
        value.push_back(0);
    else if ((value.front() & 0x80) != 0)
        value.insert(value.begin(), 0);
    return derWrap(0x02, value);
}

std::string publicPemFromBlob(const Bytes& publicBlob)
{
    if (publicBlob.size() < sizeof(BCRYPT_RSAKEY_BLOB))
        throw std::runtime_error("Invalid generated RSA key");
    BCRYPT_RSAKEY_BLOB header{};
    std::memcpy(&header, publicBlob.data(), sizeof(header));
    if (header.Magic != BCRYPT_RSAPUBLIC_MAGIC)
        throw std::runtime_error("Invalid generated RSA public key");
    const auto* exponent = publicBlob.data() + sizeof(header);
    const auto* modulus = exponent + header.cbPublicExp;
    Bytes exponentDer = derInteger(Bytes(exponent, exponent + header.cbPublicExp));
    Bytes modulusDer = derInteger(Bytes(modulus, modulus + header.cbModulus));
    Bytes rsaContent;
    rsaContent.insert(rsaContent.end(), modulusDer.begin(), modulusDer.end());
    rsaContent.insert(rsaContent.end(), exponentDer.begin(), exponentDer.end());
    const Bytes rsaSequence = derWrap(0x30, rsaContent);
    Bytes bitContent{0};
    bitContent.insert(bitContent.end(), rsaSequence.begin(), rsaSequence.end());
    const Bytes bitString = derWrap(0x03, bitContent);
    const Bytes algorithm = {0x30, 0x0d, 0x06, 0x09, 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x01, 0x01, 0x05, 0x00};
    Bytes spkiContent = algorithm;
    spkiContent.insert(spkiContent.end(), bitString.begin(), bitString.end());
    const std::string encoded = base64Encode(derWrap(0x30, spkiContent));
    std::string pem = "-----BEGIN PUBLIC KEY-----\n";
    for (std::size_t i = 0; i < encoded.size(); i += 64)
        pem += encoded.substr(i, 64) + "\n";
    return pem + "-----END PUBLIC KEY-----\n";
}

Bytes sha256(const Bytes& data)
{
    BCRYPT_ALG_HANDLE rawAlg = nullptr;
    requireNt(BCryptOpenAlgorithmProvider(&rawAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0), "SHA-256 initialization failed");
    AlgHandle alg(rawAlg, closeAlgorithm);
    DWORD objectSize = 0, resultSize = 0;
    requireNt(BCryptGetProperty(rawAlg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objectSize), sizeof(objectSize), &resultSize, 0), "SHA-256 property failed");
    Bytes object(objectSize), digest(32);
    BCRYPT_HASH_HANDLE rawHash = nullptr;
    requireNt(BCryptCreateHash(rawAlg, &rawHash, object.data(), objectSize, nullptr, 0, 0), "SHA-256 creation failed");
    HashHandle hash(rawHash, BCryptDestroyHash);
    if (!data.empty())
        requireNt(BCryptHashData(rawHash, const_cast<PUCHAR>(data.data()), static_cast<ULONG>(data.size()), 0), "SHA-256 hashing failed");
    requireNt(BCryptFinishHash(rawHash, digest.data(), static_cast<ULONG>(digest.size()), 0), "SHA-256 finalization failed");
    return digest;
}

Bytes hmacSha256(std::string_view key, std::string_view data)
{
    BCRYPT_ALG_HANDLE rawAlg = nullptr;
    requireNt(BCryptOpenAlgorithmProvider(&rawAlg, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG), "HMAC initialization failed");
    AlgHandle alg(rawAlg, closeAlgorithm);
    DWORD objectSize = 0, resultSize = 0;
    requireNt(BCryptGetProperty(rawAlg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objectSize), sizeof(objectSize), &resultSize, 0), "HMAC property failed");
    Bytes object(objectSize), digest(32);
    BCRYPT_HASH_HANDLE rawHash = nullptr;
    requireNt(BCryptCreateHash(rawAlg, &rawHash, object.data(), objectSize,
                               reinterpret_cast<PUCHAR>(const_cast<char*>(key.data())), static_cast<ULONG>(key.size()), 0),
              "HMAC creation failed");
    HashHandle hash(rawHash, BCryptDestroyHash);
    requireNt(BCryptHashData(rawHash, reinterpret_cast<PUCHAR>(const_cast<char*>(data.data())), static_cast<ULONG>(data.size()), 0), "HMAC hashing failed");
    requireNt(BCryptFinishHash(rawHash, digest.data(), static_cast<ULONG>(digest.size()), 0), "HMAC finalization failed");
    return digest;
}

Bytes aesGcm(bool encrypt, const Bytes& key, const Bytes& iv, const Bytes& input, Bytes& tag)
{
    if (key.size() != 32 || iv.size() != 12 || tag.size() != 16)
        throw std::runtime_error("Invalid AES-256-GCM key/IV/tag size");
    BCRYPT_ALG_HANDLE rawAlg = nullptr;
    requireNt(BCryptOpenAlgorithmProvider(&rawAlg, BCRYPT_AES_ALGORITHM, nullptr, 0), "AES initialization failed");
    AlgHandle alg(rawAlg, closeAlgorithm);
    requireNt(BCryptSetProperty(rawAlg, BCRYPT_CHAINING_MODE,
                                reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_GCM)),
                                sizeof(BCRYPT_CHAIN_MODE_GCM), 0), "AES-GCM configuration failed");
    DWORD objectSize = 0, resultSize = 0;
    requireNt(BCryptGetProperty(rawAlg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objectSize), sizeof(objectSize), &resultSize, 0), "AES property failed");
    Bytes object(objectSize);
    BCRYPT_KEY_HANDLE rawKey = nullptr;
    requireNt(BCryptGenerateSymmetricKey(rawAlg, &rawKey, object.data(), objectSize,
                                         const_cast<PUCHAR>(key.data()), static_cast<ULONG>(key.size()), 0),
              "AES key creation failed");
    KeyHandle aesKey(rawKey, BCryptDestroyKey);
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce = const_cast<PUCHAR>(iv.data());
    info.cbNonce = static_cast<ULONG>(iv.size());
    info.pbTag = tag.data();
    info.cbTag = static_cast<ULONG>(tag.size());
    Bytes output(input.size() + (encrypt ? 16 : 0));
    ULONG written = 0;
    const NTSTATUS result = encrypt
        ? BCryptEncrypt(rawKey, const_cast<PUCHAR>(input.data()), static_cast<ULONG>(input.size()), &info, nullptr, 0,
                        output.data(), static_cast<ULONG>(output.size()), &written, 0)
        : BCryptDecrypt(rawKey, const_cast<PUCHAR>(input.data()), static_cast<ULONG>(input.size()), &info, nullptr, 0,
                        output.data(), static_cast<ULONG>(output.size()), &written, 0);
    requireNt(result, encrypt ? "AES-GCM encryption failed" : "AES-GCM authentication failed");
    output.resize(written);
    return output;
}

Bytes createRsaKeypair(Bytes& publicBlob)
{
    BCRYPT_ALG_HANDLE rawAlg = nullptr;
    requireNt(BCryptOpenAlgorithmProvider(&rawAlg, BCRYPT_RSA_ALGORITHM, nullptr, 0), "RSA initialization failed");
    AlgHandle alg(rawAlg, closeAlgorithm);
    BCRYPT_KEY_HANDLE rawKey = nullptr;
    requireNt(BCryptGenerateKeyPair(rawAlg, &rawKey, 2048, 0), "RSA keypair generation failed");
    KeyHandle key(rawKey, BCryptDestroyKey);
    requireNt(BCryptFinalizeKeyPair(rawKey, 0), "RSA keypair finalization failed");
    DWORD size = 0, written = 0;
    requireNt(BCryptExportKey(rawKey, nullptr, BCRYPT_RSAFULLPRIVATE_BLOB, nullptr, 0, &size, 0), "RSA private key sizing failed");
    Bytes privateBlob(size);
    requireNt(BCryptExportKey(rawKey, nullptr, BCRYPT_RSAFULLPRIVATE_BLOB, privateBlob.data(), size, &written, 0), "RSA private key export failed");
    privateBlob.resize(written);
    requireNt(BCryptExportKey(rawKey, nullptr, BCRYPT_RSAPUBLIC_BLOB, nullptr, 0, &size, 0), "RSA public key sizing failed");
    publicBlob.resize(size);
    requireNt(BCryptExportKey(rawKey, nullptr, BCRYPT_RSAPUBLIC_BLOB, publicBlob.data(), size, &written, 0), "RSA public key export failed");
    publicBlob.resize(written);
    return privateBlob;
}

struct ImportedRsaKey
{
    AlgHandle algorithm;
    KeyHandle key;
};

ImportedRsaKey importRsaKey(const Bytes& blob, LPCWSTR type)
{
    BCRYPT_ALG_HANDLE rawAlg = nullptr;
    requireNt(BCryptOpenAlgorithmProvider(&rawAlg, BCRYPT_RSA_ALGORITHM, nullptr, 0), "RSA initialization failed");
    AlgHandle algorithm(rawAlg, closeAlgorithm);
    BCRYPT_KEY_HANDLE rawKey = nullptr;
    requireNt(BCryptImportKeyPair(rawAlg, nullptr, type, &rawKey,
                                  const_cast<PUCHAR>(blob.data()), static_cast<ULONG>(blob.size()), 0),
              "RSA key import failed");
    return {std::move(algorithm), KeyHandle(rawKey, BCryptDestroyKey)};
}

Bytes rsaOaepEncrypt(std::string_view pem, const Bytes& plaintext)
{
    ImportedRsaKey key = importRsaKey(rsaPublicBlob(pem), BCRYPT_RSAPUBLIC_BLOB);
    BCRYPT_OAEP_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM, nullptr, 0};
    ULONG size = 0;
    requireNt(BCryptEncrypt(key.key.get(), const_cast<PUCHAR>(plaintext.data()), static_cast<ULONG>(plaintext.size()), &padding,
                            nullptr, 0, nullptr, 0, &size, BCRYPT_PAD_OAEP), "RSA-OAEP sizing failed");
    Bytes output(size);
    requireNt(BCryptEncrypt(key.key.get(), const_cast<PUCHAR>(plaintext.data()), static_cast<ULONG>(plaintext.size()), &padding,
                            nullptr, 0, output.data(), size, &size, BCRYPT_PAD_OAEP), "RSA-OAEP encryption failed");
    output.resize(size);
    return output;
}

Bytes rsaOaepDecrypt(const Bytes& privateBlob, const Bytes& ciphertext)
{
    ImportedRsaKey key = importRsaKey(privateBlob, BCRYPT_RSAFULLPRIVATE_BLOB);
    BCRYPT_OAEP_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM, nullptr, 0};
    ULONG size = 0;
    requireNt(BCryptDecrypt(key.key.get(), const_cast<PUCHAR>(ciphertext.data()), static_cast<ULONG>(ciphertext.size()), &padding,
                            nullptr, 0, nullptr, 0, &size, BCRYPT_PAD_OAEP), "RSA-OAEP decryption sizing failed");
    Bytes output(size);
    requireNt(BCryptDecrypt(key.key.get(), const_cast<PUCHAR>(ciphertext.data()), static_cast<ULONG>(ciphertext.size()), &padding,
                            nullptr, 0, output.data(), size, &size, BCRYPT_PAD_OAEP), "RSA-OAEP decryption failed");
    output.resize(size);
    return output;
}

Bytes rsaSign(const Bytes& privateBlob, std::string_view message)
{
    const Bytes digest = sha256(Bytes(message.begin(), message.end()));
    ImportedRsaKey key = importRsaKey(privateBlob, BCRYPT_RSAFULLPRIVATE_BLOB);
    BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM};
    ULONG size = 0;
    requireNt(BCryptSignHash(key.key.get(), &padding, const_cast<PUCHAR>(digest.data()), static_cast<ULONG>(digest.size()),
                             nullptr, 0, &size, BCRYPT_PAD_PKCS1), "RSA signature sizing failed");
    Bytes signature(size);
    requireNt(BCryptSignHash(key.key.get(), &padding, const_cast<PUCHAR>(digest.data()), static_cast<ULONG>(digest.size()),
                             signature.data(), size, &size, BCRYPT_PAD_PKCS1), "RSA signing failed");
    signature.resize(size);
    return signature;
}

bool rsaVerify(std::string_view pem, std::string_view message, const Bytes& signature)
{
    const Bytes digest = sha256(Bytes(message.begin(), message.end()));
    ImportedRsaKey key = importRsaKey(rsaPublicBlob(pem), BCRYPT_RSAPUBLIC_BLOB);
    BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM};
    return BCryptVerifySignature(key.key.get(), &padding, const_cast<PUCHAR>(digest.data()), static_cast<ULONG>(digest.size()),
                                 const_cast<PUCHAR>(signature.data()), static_cast<ULONG>(signature.size()),
                                 BCRYPT_PAD_PKCS1) >= 0;
}

} // namespace

std::string randomHex(std::size_t byteCount)
{
    Bytes bytes(byteCount);
    requireNt(BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG), "Secure random generation failed");
    return hexEncode(bytes);
}

std::string computeChallengeAnswer(std::string_view token,
                                   std::string_view key,
                                   std::string_view hwid,
                                   std::string_view appId)
{
    const std::string message = std::string(key) + ":" + std::string(hwid) + ":" + std::string(appId);
    return hexEncode(hmacSha256(token, message));
}

SecureRequest createRequestEnvelope(std::string_view serverPublicKeyPem,
                                    const nlohmann::json& payload,
                                    std::string_view challengeToken,
                                    std::string_view challengeAnswer,
                                    std::string_view appId)
{
    Bytes publicBlob;
    Bytes privateBlob = createRsaKeypair(publicBlob);
    const std::string clientPublicKey = publicPemFromBlob(publicBlob);
    Bytes sessionKey(32), iv(12), tag(16);
    requireNt(BCryptGenRandom(nullptr, sessionKey.data(), static_cast<ULONG>(sessionKey.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG), "AES session key generation failed");
    requireNt(BCryptGenRandom(nullptr, iv.data(), static_cast<ULONG>(iv.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG), "AES IV generation failed");
    const Bytes encryptedKey = rsaOaepEncrypt(serverPublicKeyPem, sessionKey);
    const auto timestamp = static_cast<long long>(std::time(nullptr));
    const std::string nonce = randomHex(16);
    nlohmann::json inner = payload;
    inner["timestamp"] = timestamp;
    inner["nonce"] = nonce;
    inner["challengeToken"] = challengeToken;
    inner["challengeAnswer"] = challengeAnswer;
    inner["appId"] = appId;
    const std::string plaintext = inner.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    const Bytes ciphertext = aesGcm(true, sessionKey, iv, Bytes(plaintext.begin(), plaintext.end()), tag);
    const std::string ciphertext64 = base64Encode(ciphertext);
    const std::string signedData = std::to_string(timestamp) + "." + nonce + "." + ciphertext64;
    const Bytes signature = rsaSign(privateBlob, signedData);

    nlohmann::json envelope = {{"isEncrypted", true}, {"version", "1.0"}, {"timestamp", timestamp}, {"nonce", nonce},
                               {"ciphertext", ciphertext64}, {"iv", hexEncode(iv)}, {"tag", hexEncode(tag)},
                               {"authTag", hexEncode(tag)}, {"encryptedKey", base64Encode(encryptedKey)},
                               {"clientPublicKey", clientPublicKey}, {"clientPubKey", clientPublicKey},
                               {"signature", base64Encode(signature)}, {"challengeToken", challengeToken},
                               {"challengeAnswer", challengeAnswer}, {"appId", appId}};
    return {std::move(envelope), std::move(privateBlob)};
}

nlohmann::json decryptResponse(const nlohmann::json& envelope,
                               std::string_view serverPublicKeyPem,
                               const Bytes& clientPrivateKey)
{
    if (!envelope.value("isEncrypted", false))
        throw std::runtime_error("Сервер вернул незашифрованный ответ");
    const long long timestamp = envelope.at("timestamp").is_number()
        ? envelope.at("timestamp").get<long long>() : std::stoll(envelope.at("timestamp").get<std::string>());
    const std::string nonce = envelope.at("nonce").get<std::string>();
    const std::string cipher64 = envelope.at("ciphertext").get<std::string>();
    const std::string signedData = std::to_string(timestamp) + "." + nonce + "." + cipher64;
    const Bytes signature = base64Decode(envelope.at("signature").get<std::string>());
    std::string responseKey = envelope.value("serverPublicKey", std::string(serverPublicKeyPem));
    if (responseKey != serverPublicKeyPem || !rsaVerify(responseKey, signedData, signature))
        throw std::runtime_error("Подпись ответа UnoAuth не прошла проверку");

    const Bytes key = rsaOaepDecrypt(clientPrivateKey, base64Decode(envelope.at("encryptedKey").get<std::string>()));
    const Bytes iv = hexDecode(envelope.at("iv").get<std::string>());
    Bytes tag = hexDecode(envelope.value("authTag", envelope.value("tag", std::string{})));
    const Bytes plaintext = aesGcm(false, key, iv, base64Decode(cipher64), tag);
    return nlohmann::json::parse(plaintext.begin(), plaintext.end());
}


} // namespace loader::auth::crypto
