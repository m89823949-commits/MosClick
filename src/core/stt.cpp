#include "stt.h"

#include <algorithm>
#include <cstring>

#include "http.h"
#include "secrets.h"
#include "json.h"
#include "strutil.h"

namespace {

std::wstring speechUrl() {
    std::string key = speechApiKey();
    if (key.empty()) return L"";
    return L"https://www.google.com/speech-api/v2/recognize?client=chromium&lang=ru-RU&output=json&key=" +
           u8toW(key);
}

uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
uint32_t rd32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

}  // namespace

bool googleRecognizeWav(const std::vector<uint8_t>& wav, std::wstring& text, std::wstring& err) {
    err.clear();
    text.clear();
    if (wav.size() < 44 || memcmp(wav.data(), "RIFF", 4) != 0 || memcmp(wav.data() + 8, "WAVE", 4) != 0) {
        err = L"неподдерживаемый формат записи";
        return false;
    }
    uint16_t format = 0, channels = 0, bits = 0;
    uint32_t rate = 0;
    const uint8_t* pcm = nullptr;
    size_t pcmLen = 0;
    size_t pos = 12;
    while (pos + 8 <= wav.size()) {
        const uint8_t* hdr = wav.data() + pos;
        uint32_t chunkSize = rd32(hdr + 4);
        const uint8_t* data = hdr + 8;
        if (memcmp(hdr, "fmt ", 4) == 0 && chunkSize >= 16 && pos + 8 + 16 <= wav.size()) {
            format = rd16(data);
            channels = rd16(data + 2);
            rate = rd32(data + 4);
            bits = rd16(data + 14);
        } else if (memcmp(hdr, "data", 4) == 0) {
            pcm = data;
            pcmLen = std::min<size_t>(chunkSize, wav.size() - (pos + 8));
            break;
        }
        pos += 8 + (size_t)chunkSize + (chunkSize & 1);
    }
    if (!pcm || pcmLen == 0 || format != 1 || bits != 16 || channels == 0 || rate == 0) {
        err = L"неподдерживаемый формат записи";
        return false;
    }
    std::string body;
    if (channels == 1) {
        body.assign((const char*)pcm, pcmLen);
    } else {
        size_t frames = pcmLen / (2 * channels);
        body.resize(frames * 2);
        for (size_t i = 0; i < frames; ++i) {
            int sum = 0;
            for (uint16_t c = 0; c < channels; ++c) sum += (int16_t)rd16(pcm + (i * channels + c) * 2);
            int16_t v = (int16_t)(sum / channels);
            body[i * 2] = (char)(v & 0xFF);
            body[i * 2 + 1] = (char)((v >> 8) & 0xFF);
        }
    }

    std::wstring url = speechUrl();
    if (url.empty()) {
        err = L"Не задан ключ Google Speech. Добавь его: MosClick.exe --set-key google_speech <ключ>";
        return false;
    }
    HttpResult r;
    for (int attempt = 0; attempt < 3; ++attempt) {
        HttpClient http;
        http.rawHeaders = true;
        http.serviceName = L"Google Speech";
        std::vector<std::pair<std::wstring, std::wstring>> headers = {
            {L"Accept", L"*/*"},
            {L"Content-Type", L"audio/l16; rate=" + std::to_wstring(rate) + L"; channels=1"},
        };
        r = http.request(L"POST", url, headers, &body);
        if (r.ok() && r.status == 200) break;
        bool retryable = !r.ok() || r.status == 429 || r.status >= 500;
        if (!retryable || attempt == 2) break;
        Sleep(700 * (attempt + 1));
    }
    if (!r.ok()) {
        err = r.error;
        return false;
    }
    if (r.status == 400 || r.status == 401 || r.status == 403) {
        err = L"Google Speech: ключ не принят (HTTP " + std::to_wstring(r.status) + L")";
        return false;
    }
    if (r.status == 429) {
        err = L"Google Speech: слишком много запросов — попробуй через минуту";
        return false;
    }
    if (r.status != 200) {
        err = L"Google Speech вернул HTTP " + std::to_wstring(r.status);
        return false;
    }
    std::string best;
    size_t start = 0;
    while (start < r.body.size()) {
        size_t nl = r.body.find('\n', start);
        std::string line = r.body.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
        start = nl == std::string::npos ? r.body.size() : nl + 1;
        size_t a = line.find_first_not_of(" \t\r");
        if (a == std::string::npos) continue;
        JVal obj;
        if (!jsonParse(line.substr(a), obj) || obj.type != JVal::Obj) continue;
        const JVal* results = obj.get("result");
        if (!results || results->type != JVal::Arr) continue;
        for (const auto& res : results->arr) {
            if (res.type != JVal::Obj) continue;
            const JVal* alts = res.get("alternative");
            if (!alts || alts->type != JVal::Arr) continue;
            for (const auto& alt : alts->arr) {
                if (alt.type != JVal::Obj) continue;
                const JVal* tr = alt.get("transcript");
                if (tr && tr->type == JVal::Str && !tr->str.empty()) {
                    best = tr->str;
                    break;
                }
            }
            if (!best.empty()) break;
        }
    }
    if (best.empty()) {
        err = L"Речь не распознана — попробуй ещё раз";
        return false;
    }
    text = u8toW(best);
    return true;
}
