// Starry Guard native core: SHA-256/HMAC primitives, 12-layer cache codec, handshake/request signing.
#include <jni.h>
#include <android/log.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>
#include <algorithm>
#include <ctime>

#include "guard_params.h"

#define LOG_TAG "StarryGuard"

namespace {

typedef std::array<uint8_t, 32> Hash32;
typedef std::array<uint8_t, 16> Nonce16;

// ---------------- SHA-256 ----------------
const uint32_t K256[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};
inline uint32_t rotr32(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

void sha256_transform(uint32_t state[8], const uint8_t block[64]) {
    uint32_t w[64];
    for (int i = 0; i < 16; ++i) w[i] = (uint32_t(block[i*4])<<24)|(uint32_t(block[i*4+1])<<16)|(uint32_t(block[i*4+2])<<8)|block[i*4+3];
    for (int i = 16; i < 64; ++i) {
        uint32_t s0 = rotr32(w[i-15],7) ^ rotr32(w[i-15],18) ^ (w[i-15]>>3);
        uint32_t s1 = rotr32(w[i-2],17) ^ rotr32(w[i-2],19) ^ (w[i-2]>>10);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    uint32_t a=state[0],b=state[1],c=state[2],d=state[3],e=state[4],f=state[5],g=state[6],h=state[7];
    for (int i = 0; i < 64; ++i) {
        uint32_t S1 = rotr32(e,6) ^ rotr32(e,11) ^ rotr32(e,25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = h + S1 + ch + K256[i] + w[i];
        uint32_t S0 = rotr32(a,2) ^ rotr32(a,13) ^ rotr32(a,22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;
        h=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
    }
    state[0]+=a; state[1]+=b; state[2]+=c; state[3]+=d; state[4]+=e; state[5]+=f; state[6]+=g; state[7]+=h;
}

Hash32 sha256(const uint8_t* data, size_t len) {
    uint32_t state[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    uint8_t block[64]; size_t pos = 0;
    uint64_t bitlen = uint64_t(len) * 8;
    while (len - pos >= 64) { sha256_transform(state, data + pos); pos += 64; }
    size_t rem = len - pos; memset(block, 0, 64); if (rem) memcpy(block, data + pos, rem);
    block[rem] = 0x80;
    if (rem >= 56) { sha256_transform(state, block); memset(block, 0, 64); }
    for (int i = 0; i < 8; ++i) block[63 - i] = uint8_t(bitlen >> (i * 8));
    sha256_transform(state, block);
    Hash32 out;
    for (int i = 0; i < 8; ++i) { out[i*4] = uint8_t(state[i] >> 24); out[i*4+1] = uint8_t(state[i] >> 16); out[i*4+2] = uint8_t(state[i] >> 8); out[i*4+3] = uint8_t(state[i]); }
    return out;
}

Hash32 hmac_sha256(const uint8_t* key, size_t klen, const uint8_t* data, size_t len) {
    uint8_t k[64]; memset(k, 0, 64);
    if (klen > 64) { Hash32 h = sha256(key, klen); memcpy(k, h.data(), 32); } else memcpy(k, key, klen);
    uint8_t ipad[64], opad[64];
    for (int i = 0; i < 64; ++i) { ipad[i] = k[i] ^ 0x36; opad[i] = k[i] ^ 0x5c; }
    std::vector<uint8_t> inner; inner.reserve(64 + len); inner.insert(inner.end(), ipad, ipad + 64); inner.insert(inner.end(), data, data + len);
    Hash32 ih = sha256(inner.data(), inner.size());
    uint8_t outer[96]; memcpy(outer, opad, 64); memcpy(outer + 64, ih.data(), 32);
    return sha256(outer, 96);
}

Hash32 hmac(const Hash32& key, const std::string& msg) {
    return hmac_sha256(key.data(), key.size(), reinterpret_cast<const uint8_t*>(msg.data()), msg.size());
}
Hash32 hmac(const Hash32& key, const std::vector<uint8_t>& msg) {
    return hmac_sha256(key.data(), key.size(), msg.data(), msg.size());
}

std::string to_hex(const uint8_t* data, size_t len) {
    static const char* HEX = "0123456789abcdef";
    std::string s; s.reserve(len * 2);
    for (size_t i = 0; i < len; ++i) { s.push_back(HEX[(data[i] >> 4) & 15]); s.push_back(HEX[data[i] & 15]); }
    return s;
}
bool from_hex(const std::string& s, std::vector<uint8_t>& out) {
    if (s.size() % 2 != 0) return false;
    out.clear(); out.reserve(s.size() / 2);
    auto val = [](char c) -> int { if (c>='0'&&c<='9') return c-'0'; if (c>='a'&&c<='f') return c-'a'+10; if (c>='A'&&c<='F') return c-'A'+10; return -1; };
    for (size_t i = 0; i < s.size(); i += 2) { int hi = val(s[i]), lo = val(s[i+1]); if (hi < 0 || lo < 0) return false; out.push_back(uint8_t((hi << 4) | lo)); }
    return true;
}
bool hex_to_hash32(const std::string& s, Hash32& out) {
    std::vector<uint8_t> b; if (!from_hex(s, b) || b.size() != 32) return false;
    memcpy(out.data(), b.data(), 32); return true;
}

inline uint8_t rotl8(uint8_t x, int n) { n &= 7; return n ? uint8_t((x << n) | (x >> (8 - n))) : x; }
inline uint8_t rotr8(uint8_t x, int n) { n &= 7; return n ? uint8_t((x >> n) | (x << (8 - n))) : x; }

std::vector<uint8_t> stream_xor(const Hash32& key, const uint8_t nonce[16], const std::vector<uint8_t>& data) {
    std::vector<uint8_t> pre(4 + 16); memcpy(pre.data(), "enc|", 4); memcpy(pre.data() + 4, nonce, 16);
    Hash32 stream_key = hmac(key, pre);
    std::vector<uint8_t> out(data.size());
    for (size_t off = 0; off < data.size(); off += 32) {
        uint8_t nonce_ctr[20]; memcpy(nonce_ctr, nonce, 16);
        uint32_t ctr = uint32_t(off / 32); nonce_ctr[16]=uint8_t(ctr>>24); nonce_ctr[17]=uint8_t(ctr>>16); nonce_ctr[18]=uint8_t(ctr>>8); nonce_ctr[19]=uint8_t(ctr);
        Hash32 block = hmac_sha256(stream_key.data(), 32, nonce_ctr, 20);
        size_t chunk = std::min<size_t>(32, data.size() - off);
        for (size_t i = 0; i < chunk; ++i) out[off + i] = data[off + i] ^ block[i];
    }
    return out;
}

Hash32 payload_tag(const Hash32& key, const std::string& scope, const uint8_t nonce[16], const std::vector<uint8_t>& ct) {
    std::vector<uint8_t> mk(4 + 16); memcpy(mk.data(), "mac|", 4); memcpy(mk.data() + 4, nonce, 16);
    Hash32 mac_key = hmac(key, mk);
    std::vector<uint8_t> msg(scope.begin(), scope.end()); msg.push_back('|'); msg.insert(msg.end(), nonce, nonce + 16); msg.insert(msg.end(), ct.begin(), ct.end());
    return hmac(mac_key, msg);
}

Hash32 verify_key_from_seed() {
    uint8_t seed[32]; for (int i = 0; i < 32; ++i) seed[i] = uint8_t(GUARD_SEED_A[i] ^ GUARD_SEED_B[i]);
    const char* label = "guard-core-build-key-v1";
    return hmac_sha256(seed, 32, reinterpret_cast<const uint8_t*>(label), strlen(label));
}

void random_bytes(uint8_t* out, size_t n) {
    FILE* f = fopen("/dev/urandom", "rb");
    if (f) { size_t got = fread(out, 1, n, f); fclose(f); if (got == n) return; }
    uint64_t x = uint64_t(time(nullptr)) ^ uint64_t(reinterpret_cast<uintptr_t>(out));
    for (size_t i = 0; i < n; ++i) { x = x * 6364136223846793005ULL + 1442695040888963407ULL; out[i] = uint8_t(x >> 33); }
}

// ---------------- 12-layer cache codec ----------------
struct Sbox { uint8_t fwd[256]; uint8_t inv[256]; };

Sbox make_sbox(const Hash32& vk) {
    Sbox sb{}; for (int i = 0; i < 256; ++i) sb.fwd[i] = uint8_t(i);
    uint8_t stream[256];
    for (int b = 0; b < 256; b += 32) {
        std::string msg = "guard-sbox-v1|" + std::to_string(b);
        Hash32 h = hmac(vk, msg); memcpy(stream + b, h.data(), 32);
    }
    for (int i = 255; i > 0; --i) { int j = stream[i] % (i + 1); std::swap(sb.fwd[i], sb.fwd[j]); }
    for (int i = 0; i < 256; ++i) sb.inv[sb.fwd[i]] = uint8_t(i);
    return sb;
}

void round_keys(const Hash32& vk, const uint8_t nonce[16], uint8_t keys[12][32], uint8_t shifts[12]) {
    for (int r = 0; r < 12; ++r) {
        std::vector<uint8_t> msg;
        const char* label = "guard-round-v1|";
        msg.insert(msg.end(), label, label + strlen(label)); msg.push_back(uint8_t(r)); msg.push_back('|'); msg.insert(msg.end(), nonce, nonce + 16);
        Hash32 h = hmac(vk, msg); memcpy(keys[r], h.data(), 32);
        shifts[r] = uint8_t(1 + ((h[0] ^ h[7] ^ r) % 7));
    }
}

void forward_layers(std::vector<uint8_t>& data, const Hash32& vk, const uint8_t nonce[16]) {
    Sbox sb = make_sbox(vk);
    for (auto& b : data) b = sb.fwd[b];
    uint8_t keys[12][32]; uint8_t shifts[12]; round_keys(vk, nonce, keys, shifts);
    for (int r = 0; r < 12; ++r) {
        if (data.empty()) break;
        for (size_t i = 0; i < data.size(); ++i) {
            uint8_t k1 = keys[r][i % 16], k2 = keys[r][16 + (i % 16)];
            uint8_t b = uint8_t(data[i] ^ k1);
            b = rotl8(b, shifts[r]);
            b = uint8_t(b + k2);
            data[i] = b;
        }
        if (r % 2 == 0) std::reverse(data.begin(), data.end());
        else std::rotate(data.begin(), data.begin() + 1, data.end());
    }
}

void inverse_layers(std::vector<uint8_t>& data, const Hash32& vk, const uint8_t nonce[16]) {
    Sbox sb = make_sbox(vk);
    uint8_t keys[12][32]; uint8_t shifts[12]; round_keys(vk, nonce, keys, shifts);
    for (int r = 11; r >= 0; --r) {
        if (data.empty()) break;
        if (r % 2 == 0) std::reverse(data.begin(), data.end());
        else std::rotate(data.begin(), data.end() - 1, data.end());
        for (size_t i = 0; i < data.size(); ++i) {
            uint8_t k1 = keys[r][i % 16], k2 = keys[r][16 + (i % 16)];
            uint8_t b = uint8_t(data[i] - k2);
            b = rotr8(b, shifts[r]);
            b = uint8_t(b ^ k1);
            data[i] = b;
        }
    }
    for (auto& b : data) b = sb.inv[b];
}

const uint8_t CACHE_VERSION = 1;

std::vector<uint8_t> cache_encrypt(const std::string& scope, const std::vector<uint8_t>& plain,
                                   const std::string& device_id, const std::string& install_hex) {
    uint8_t seed[32]; for (int i = 0; i < 32; ++i) seed[i] = uint8_t(GUARD_SEED_A[i] ^ GUARD_SEED_B[i]);
    Hash32 vk = verify_key_from_seed();
    uint8_t nonce[16]; random_bytes(nonce, 16);
    std::vector<uint8_t> dev_msg;
    { std::string s = "guard-device-v1|" + device_id + "|" + install_hex; dev_msg.assign(s.begin(), s.end()); }
    Hash32 device_key = hmac(vk, dev_msg);
    std::string nonce_hex = to_hex(nonce, 16);
    Hash32 cache_key = hmac(device_key, "guard-cache-key-v1|" + scope + "|" + nonce_hex);
    std::vector<uint8_t> ct = stream_xor(cache_key, nonce, plain);
    std::vector<uint8_t> mac_msg;
    {
        std::string s = "guard-cache-v1|" + scope + "|" + std::string(GUARD_CORE_BUILD_ID) + "|" + nonce_hex + "|";
        mac_msg.assign(s.begin(), s.end()); mac_msg.insert(mac_msg.end(), ct.begin(), ct.end());
    }
    std::vector<uint8_t> mk(4 + 16); memcpy(mk.data(), "mac|", 4); memcpy(mk.data() + 4, nonce, 16);
    Hash32 mac_key = hmac(cache_key, mk);
    Hash32 tag = hmac(mac_key, mac_msg);
    std::vector<uint8_t> payload = ct; payload.insert(payload.end(), tag.begin(), tag.end());
    forward_layers(payload, vk, nonce);
    Hash32 magic_hash = hmac_sha256(seed, 32, reinterpret_cast<const uint8_t*>("guard-magic-v1"), 14);
    std::vector<uint8_t> out; out.resize(32 + payload.size());
    memcpy(out.data(), magic_hash.data(), 4);
    out[4] = CACHE_VERSION;
    out[5] = uint8_t(0xA7 ^ (GUARD_PARAMS_VARIANT & 0x7F));
    out[6] = uint8_t(GUARD_WM_TAG[0] ^ nonce[0]);
    out[7] = uint8_t(GUARD_PARAMS_VARIANT & 0xFF);
    memcpy(out.data() + 8, nonce, 16);
    uint32_t plen = uint32_t(payload.size());
    out[24] = uint8_t(plen >> 24); out[25] = uint8_t(plen >> 16); out[26] = uint8_t(plen >> 8); out[27] = uint8_t(plen);
    out[28] = GUARD_WM_TAG[0]; out[29] = GUARD_WM_TAG[1]; out[30] = GUARD_WM_TAG[2]; out[31] = GUARD_WM_TAG[3];
    memcpy(out.data() + 32, payload.data(), payload.size());
    size_t decoy_len = 1 + (nonce[1] % 16);
    out.resize(out.size() + decoy_len);
    for (size_t i = 0; i < decoy_len; ++i) out[out.size() - decoy_len + i] = uint8_t(nonce[2 + (i % 8)] ^ i);
    return out;
}

bool cache_decrypt(const std::string& scope, const std::vector<uint8_t>& blob,
                   const std::string& device_id, const std::string& install_hex, std::vector<uint8_t>& plain) {
    if (blob.size() < 32 + 32) return false;
    uint8_t seed[32]; for (int i = 0; i < 32; ++i) seed[i] = uint8_t(GUARD_SEED_A[i] ^ GUARD_SEED_B[i]);
    Hash32 magic_hash = hmac_sha256(seed, 32, reinterpret_cast<const uint8_t*>("guard-magic-v1"), 14);
    if (memcmp(blob.data(), magic_hash.data(), 4) != 0) return false;
    if (blob[4] != CACHE_VERSION) return false;
    if (blob[5] != uint8_t(0xA7 ^ (GUARD_PARAMS_VARIANT & 0x7F))) return false;
    uint8_t nonce[16]; memcpy(nonce, blob.data() + 8, 16);
    if (blob[6] != uint8_t(GUARD_WM_TAG[0] ^ nonce[0])) return false;
    if (blob[28] != GUARD_WM_TAG[0] || blob[29] != GUARD_WM_TAG[1] || blob[30] != GUARD_WM_TAG[2] || blob[31] != GUARD_WM_TAG[3]) return false;
    uint32_t plen = (uint32_t(blob[24]) << 24) | (uint32_t(blob[25]) << 16) | (uint32_t(blob[26]) << 8) | blob[27];
    if (plen < 32 || size_t(32) + plen > blob.size()) return false;
    std::vector<uint8_t> payload(blob.begin() + 32, blob.begin() + 32 + plen);
    Hash32 vk = verify_key_from_seed();
    inverse_layers(payload, vk, nonce);
    std::vector<uint8_t> ct(payload.begin(), payload.end() - 32);
    Hash32 tag; memcpy(tag.data(), payload.data() + payload.size() - 32, 32);
    std::vector<uint8_t> dev_msg; { std::string s = "guard-device-v1|" + device_id + "|" + install_hex; dev_msg.assign(s.begin(), s.end()); }
    Hash32 device_key = hmac(vk, dev_msg);
    std::string nonce_hex = to_hex(nonce, 16);
    Hash32 cache_key = hmac(device_key, "guard-cache-key-v1|" + scope + "|" + nonce_hex);
    std::vector<uint8_t> mac_msg;
    { std::string s = "guard-cache-v1|" + scope + "|" + std::string(GUARD_CORE_BUILD_ID) + "|" + nonce_hex + "|"; mac_msg.assign(s.begin(), s.end()); mac_msg.insert(mac_msg.end(), ct.begin(), ct.end()); }
    std::vector<uint8_t> mk(4 + 16); memcpy(mk.data(), "mac|", 4); memcpy(mk.data() + 4, nonce, 16);
    Hash32 mac_key = hmac(cache_key, mk);
    Hash32 expected = hmac(mac_key, mac_msg);
    if (memcmp(expected.data(), tag.data(), 32) != 0) return false;
    plain = stream_xor(cache_key, nonce, ct);
    return true;
}

// ---------------- JNI helpers / session state ----------------
std::string jstr(JNIEnv* env, jstring s) {
    if (!s) return "";
    const char* c = env->GetStringUTFChars(s, nullptr);
    std::string out(c ? c : "");
    if (c) env->ReleaseStringUTFChars(s, c);
    return out;
}
jstring to_jstr(JNIEnv* env, const std::string& s) { return env->NewStringUTF(s.c_str()); }
std::vector<uint8_t> jbytes(JNIEnv* env, jbyteArray a) {
    if (!a) return {};
    jsize n = env->GetArrayLength(a);
    std::vector<uint8_t> out;
    out.resize(static_cast<size_t>(n));
    if (n > 0) env->GetByteArrayRegion(a, 0, n, reinterpret_cast<jbyte*>(out.data()));
    return out;
}
jbyteArray to_jbytes(JNIEnv* env, const std::vector<uint8_t>& v) {
    jbyteArray a = env->NewByteArray(jsize(v.size()));
    if (a && !v.empty()) env->SetByteArrayRegion(a, 0, jsize(v.size()), reinterpret_cast<const jbyte*>(v.data()));
    return a;
}

std::mutex g_mu;
Hash32 g_pending_key{};
bool g_has_pending = false;
Hash32 g_session_key{};
bool g_has_session = false;
std::string g_session_id;

class ByteGuard {
public:
    std::vector<uint8_t>& v;
    explicit ByteGuard(std::vector<uint8_t>& x) : v(x) {}
    ~ByteGuard() { if (!v.empty()) { volatile uint8_t* p = v.data(); for (size_t i = 0; i < v.size(); ++i) p[i] = 0; } }
};

Hash32 compute_proof_session(const std::string& challenge, const std::string& server_nonce,
                             const std::string& device_id, const std::string& install_id,
                             const std::string& host_cert, Hash32& session_out) {
    Hash32 vk = verify_key_from_seed();
    std::string proof_msg = "guard-proof-v1|" + std::string(GUARD_CORE_BUILD_ID) + "|" + device_id + "|" + install_id + "|" + challenge + "|" + server_nonce + "|" + host_cert;
    Hash32 proof = hmac(vk, proof_msg);
    std::string sess_msg = "guard-session-v1|" + std::string(GUARD_CORE_BUILD_ID) + "|" + device_id + "|" + install_id + "|" + challenge + "|" + server_nonce + "|" + host_cert;
    session_out = hmac(vk, sess_msg);
    return proof;
}

} // namespace

extern "C" JNIEXPORT jstring JNICALL
Java_com_starry_menu_host_guard_GuardNative_nativeCoreBuildId(JNIEnv* env, jclass) {
    return to_jstr(env, GUARD_CORE_BUILD_ID);
}
extern "C" JNIEXPORT jstring JNICALL
Java_com_starry_menu_host_guard_GuardNative_nativeCoreVersion(JNIEnv* env, jclass) {
    return to_jstr(env, GUARD_CORE_VERSION);
}
extern "C" JNIEXPORT jstring JNICALL
Java_com_starry_menu_host_guard_GuardNative_nativeWatermark(JNIEnv* env, jclass) {
    return to_jstr(env, GUARD_WATERMARK);
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_starry_menu_host_guard_GuardNative_nativeBeginHandshake(JNIEnv* env, jclass, jstring challenge, jstring serverNonce, jstring deviceId, jstring installId, jstring hostCert) {
    std::string c = jstr(env, challenge), sn = jstr(env, serverNonce), dev = jstr(env, deviceId), inst = jstr(env, installId), hc = jstr(env, hostCert);
    Hash32 sess{};
    Hash32 proof = compute_proof_session(c, sn, dev, inst, hc, sess);
    { std::lock_guard<std::mutex> lk(g_mu); g_pending_key = sess; g_has_pending = true; }
    return to_jstr(env, to_hex(proof.data(), 32));
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_starry_menu_host_guard_GuardNative_nativeActivateSession(JNIEnv* env, jclass, jstring sessionId) {
    std::string sid = jstr(env, sessionId);
    std::lock_guard<std::mutex> lk(g_mu);
    if (!g_has_pending || sid.empty()) return JNI_FALSE;
    g_session_key = g_pending_key;
    g_has_session = true; g_session_id = sid;
    g_has_pending = false;
    return JNI_TRUE;
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_starry_menu_host_guard_GuardNative_nativeSignRequest(JNIEnv* env, jclass, jstring method, jstring path, jstring timestamp, jstring nonce, jstring bodySha, jstring deviceId) {
    std::string canonical = jstr(env, method) + "\n" + jstr(env, path) + "\n" + jstr(env, timestamp) + "\n" + jstr(env, nonce) + "\n" + jstr(env, bodySha) + "\n" + jstr(env, deviceId) + "\n" + std::string(GUARD_CORE_BUILD_ID);
    std::lock_guard<std::mutex> lk(g_mu);
    if (!g_has_session) return to_jstr(env, "");
    Hash32 sig = hmac(g_session_key, canonical);
    return to_jstr(env, to_hex(sig.data(), 32));
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_com_starry_menu_host_guard_GuardNative_nativeEncryptCache(JNIEnv* env, jclass, jstring scope, jbyteArray plain, jstring deviceId, jstring installHex) {
    std::vector<uint8_t> data = jbytes(env, plain);
    std::vector<uint8_t> out = cache_encrypt(jstr(env, scope), data, jstr(env, deviceId), jstr(env, installHex));
    ByteGuard guard(data);
    return to_jbytes(env, out);
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_com_starry_menu_host_guard_GuardNative_nativeDecryptCache(JNIEnv* env, jclass, jstring scope, jbyteArray blob, jstring deviceId, jstring installHex) {
    std::vector<uint8_t> data = jbytes(env, blob);
    std::vector<uint8_t> plain;
    if (!cache_decrypt(jstr(env, scope), data, jstr(env, deviceId), jstr(env, installHex), plain)) return nullptr;
    return to_jbytes(env, plain);
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_com_starry_menu_host_guard_GuardNative_nativeDecryptResponse(JNIEnv* env, jclass, jstring nonceHex, jbyteArray ctBytes, jstring tagHex) {
    std::vector<uint8_t> nonce, tag;
    if (!from_hex(jstr(env, nonceHex), nonce) || nonce.size() != 16 || !from_hex(jstr(env, tagHex), tag) || tag.size() != 32) return nullptr;
    std::vector<uint8_t> ct = jbytes(env, ctBytes);
    std::lock_guard<std::mutex> lk(g_mu);
    if (!g_has_session) return nullptr;
    Hash32 expected = payload_tag(g_session_key, "resp", nonce.data(), ct);
    if (memcmp(expected.data(), tag.data(), 32) != 0) return nullptr;
    std::vector<uint8_t> plain = stream_xor(g_session_key, nonce.data(), ct);
    return to_jbytes(env, plain);
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_starry_menu_host_guard_GuardNative_nativeSelfTest(JNIEnv* env, jclass) {
    const char* msg = "abc";
    Hash32 h = sha256(reinterpret_cast<const uint8_t*>(msg), 3);
    if (to_hex(h.data(), 32) != "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") return to_jstr(env, "sha256_fail");
    uint8_t key[20]; memset(key, 0x0b, 20);
    const char* hm = "Hi There";
    Hash32 hh = hmac_sha256(key, 20, reinterpret_cast<const uint8_t*>(hm), 8);
    if (to_hex(hh.data(), 32) != "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7") return to_jstr(env, "hmac_fail");
    std::string sample = "{\"ok\":true,\"hello\":\"guard\"}";
    std::vector<uint8_t> plain(sample.begin(), sample.end());
    auto blob = cache_encrypt("selftest", plain, "dev_selftest", "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff");
    std::vector<uint8_t> back;
    if (!cache_decrypt("selftest", blob, "dev_selftest", "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff", back) || back != plain) return to_jstr(env, "cache_roundtrip_fail");
    std::vector<uint8_t> bad = blob; bad[32] ^= 0x55;
    if (cache_decrypt("selftest", bad, "dev_selftest", "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff", back)) return to_jstr(env, "cache_tamper_accepted");
    if (cache_decrypt("selftest", blob, "dev_other", "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff", back)) return to_jstr(env, "cache_device_mismatch_accepted");
    return to_jstr(env, "ok");
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_starry_menu_host_guard_GuardNative_nativeVerifyCore(JNIEnv*, jclass) {
    uint8_t seed[32]; bool nonzero = false;
    for (int i = 0; i < 32; ++i) { seed[i] = uint8_t(GUARD_SEED_A[i] ^ GUARD_SEED_B[i]); if (seed[i]) nonzero = true; }
    return nonzero ? JNI_TRUE : JNI_FALSE;
}
