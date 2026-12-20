#include "qr.hpp"
#include "cover.hpp"
#include <ntream/share_link.hpp>
#include <quirc/quirc.h>
#include <algorithm>
#include <memory>
#include <set>
std::vector<ntream::DetailLink> decodeShareQr(const std::string& body, QrDecodeState* state) {
    auto setState=[&](QrDecodeState value){if(state) *state=value;};
    setState(QrDecodeState::InvalidImage);
    std::vector<ntream::DetailLink> links;
    std::vector<std::uint8_t> pixels;
    int w=0,h=0;
    if(!decodeQrPixels(body,pixels,w,h)) return links;
    setState(QrDecodeState::AllocationFailed);
    std::unique_ptr<quirc,decltype(&quirc_destroy)> qr(quirc_new(),quirc_destroy);
    if(!qr || quirc_resize(qr.get(),w,h)<0) return links;
    int actualW=0,actualH=0;
    auto* target=quirc_begin(qr.get(),&actualW,&actualH);
    if(!target || actualW!=w || actualH!=h) return links;
    std::copy(pixels.begin(),pixels.end(),target);
    quirc_end(qr.get());
    setState(quirc_count(qr.get())?QrDecodeState::DecodeFailed:QrDecodeState::NotFound);
    bool decoded=false;
    std::set<std::string> seen;
    for(int i=0;i<std::min(quirc_count(qr.get()),16);++i) {
        quirc_code code{};
        quirc_data data{};
        quirc_extract(qr.get(),i,&code);
        auto rc=quirc_decode(&code,&data);
        if(rc!=QUIRC_SUCCESS) {quirc_flip(&code);rc=quirc_decode(&code,&data);}
        if(rc!=QUIRC_SUCCESS) continue;
        decoded=true;
        if(data.payload_len<=0 || data.payload_len>2048) continue;
        const std::string url(reinterpret_cast<const char*>(data.payload),data.payload_len);
        const auto provider=ntream::cloudShareProvider(url);
        if(!provider.empty() && seen.insert(url).second) links.push_back({provider,url});
    }
    if(!links.empty()) setState(QrDecodeState::Success);
    else if(decoded) setState(QrDecodeState::UnsupportedPayload);
    return links;
}
