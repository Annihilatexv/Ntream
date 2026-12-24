#include <ntream/cloud_auth.hpp>
#include <sys/select.h>
#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <chrono>
#include <thread>
#include <random>
#include <array>
#include <memory>
#include <limits>
#include <set>
#include <ctime>
#ifdef NTREAM_SWITCH
#include <switch.h>
#endif

namespace ntream {
namespace {
using Json=nlohmann::json;
using Clock=std::chrono::steady_clock;
constexpr std::size_t limit=256*1024;
constexpr std::size_t sessionLimit=32*1024;
constexpr const char* loginBase="https://uop.quark.cn/cas/ajax/";
bool printable(const std::string& value,std::size_t max) {
    if(value.empty() || value.size()>max)return false;
    for(unsigned char c:value)if(c<33 || c>126)return false;
    return true;
}
std::string encode(const std::string& s) {
    std::string out;
    const char* hex="0123456789ABCDEF";
    for(unsigned char c:s) {
        if((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c=='~')out+=static_cast<char>(c);
        else {out+='%';out+=hex[c>>4];out+=hex[c&15];}
    }
    return out;
}
std::string requestId() {
    std::array<unsigned char,16> bytes{};
#ifdef NTREAM_SWITCH
    randomGet(bytes.data(),bytes.size());
#else
    std::random_device rng;
    for(auto& b:bytes)b=static_cast<unsigned char>(rng());
#endif
    bytes[6]=(bytes[6]&15)|64;bytes[8]=(bytes[8]&63)|128;
    std::string s;const char* hex="0123456789abcdef";
    for(unsigned i=0;i<bytes.size();++i){
        if(i==4||i==6||i==8||i==10)s+='-';
        s+=hex[bytes[i]>>4];s+=hex[bytes[i]&15];
    }
    return s;
}
std::string member(const Json& doc,const char* key) {
    if(!doc.is_object() || !doc.contains("data") || !doc["data"].is_object())return {};
    const auto& d=doc["data"];
    if(!d.contains("members")||!d["members"].is_object())return {};
    const auto& m=d["members"];
    if(!m.contains(key)||!m[key].is_string())return {};
    auto value=m[key].get<std::string>();
    return printable(value,1024)?value:std::string{};
}
long status(const Json& doc) {
    if(!doc.is_object()||!doc.contains("status")||!doc["status"].is_number_integer())return -1;
    try {return doc["status"].get<long>();}catch(...){return -1;}
}
// Preserve original host-only/domain, path, secure and expiry attributes. Do not
// promote pan.quark.cn or uop.quark.cn host-only cookies to drive-pc.quark.cn.
bool validRecord(const std::string& line) {
    if(line.empty()||line.size()>8192)return false;
    for(unsigned char c:line)if((c<32&&c!='\t')||c>126)return false;
    std::array<std::string,7> fields{};
    std::size_t begin=0;
    for(unsigned i=0;i<fields.size();++i){
        auto end=line.find('\t',begin);
        if((i<6 && end==std::string::npos)||(i==6 && end!=std::string::npos))return false;
        fields[i]=line.substr(begin,end==std::string::npos?end:end-begin);
        if(i<6)begin=end+1;
    }
    std::string domain=fields[0];
    if(domain.compare(0,10,"#HttpOnly_")==0)domain.erase(0,10);
    const bool domainCookie=(domain==".quark.cn"||domain=="quark.cn")&&fields[1]=="TRUE";
    const bool driveCookie=(domain=="drive-pc.quark.cn"||domain==".drive-pc.quark.cn"||
                            domain=="drive.quark.cn"||domain==".drive.quark.cn")&&
        (fields[1]=="TRUE"||fields[1]=="FALSE");
    if(!domainCookie&&!driveCookie)return false;
    if(fields[2].empty()||fields[2][0]!='/'||(fields[3]!="TRUE"&&fields[3]!="FALSE"))return false;
    if(fields[4].empty()||fields[4].size()>12)return false;
    for(char c:fields[4])if(c<'0'||c>'9')return false;
    if(!printable(fields[5],256)||fields[6].size()>4096)return false;
    if(fields[5].find_first_of("=; ,")!=std::string::npos||fields[6].find(';')!=std::string::npos)return false;
    return true;
}
struct Buffer{std::string body;bool exceeded=false;};
std::size_t receive(char* p,std::size_t size,std::size_t n,void* data) {
    auto& b=*static_cast<Buffer*>(data);
    if(size&&n>std::numeric_limits<std::size_t>::max()/size)return 0;
    auto count=size*n;
    if(count>limit-b.body.size()){b.exceeded=true;return 0;}
    try{b.body.append(p,count);}catch(...){return 0;}
    return count;
}
int progress(void* p,curl_off_t,curl_off_t,curl_off_t,curl_off_t){
    return static_cast<const std::atomic<bool>*>(p)->load()?1:0;
}
bool get(CURL* h,const std::string& url,const std::atomic<bool>& cancel,std::string& body,std::string& error) {
    if(cancel.load()){error="登录已取消";return false;}
    Buffer buffer;CURLcode setup=CURLE_OK;
    auto option=[&](CURLoption k,auto v){if(setup==CURLE_OK)setup=curl_easy_setopt(h,k,v);};
    option(CURLOPT_URL,url.c_str());
#if LIBCURL_VERSION_NUM >= 0x075500
    option(CURLOPT_PROTOCOLS_STR,"https");
#else
    option(CURLOPT_PROTOCOLS,static_cast<long>(CURLPROTO_HTTPS));
#endif
    option(CURLOPT_COOKIEFILE,"");
    option(CURLOPT_SSL_VERIFYPEER,1L);option(CURLOPT_SSL_VERIFYHOST,2L);
    option(CURLOPT_FOLLOWLOCATION,0L);option(CURLOPT_NOSIGNAL,1L);
    option(CURLOPT_CONNECTTIMEOUT,10L);option(CURLOPT_TIMEOUT,20L);
    option(CURLOPT_USERAGENT,"Ntream/0.0.67");option(CURLOPT_ACCEPT_ENCODING,"");
    option(CURLOPT_WRITEFUNCTION,&receive);option(CURLOPT_WRITEDATA,&buffer);
    option(CURLOPT_NOPROGRESS,0L);option(CURLOPT_XFERINFOFUNCTION,&progress);
    option(CURLOPT_XFERINFODATA,const_cast<std::atomic<bool>*>(&cancel));
    const auto rc=setup==CURLE_OK?curl_easy_perform(h):setup;
    long http=0;curl_easy_getinfo(h,CURLINFO_RESPONSE_CODE,&http);
    if(cancel.load()){error="登录已取消";return false;}
    if(rc!=CURLE_OK){error=buffer.exceeded?"认证响应超出限制":"认证 HTTPS 请求失败";return false;}
    if(http!=200){error="认证服务 HTTP "+std::to_string(http);return false;}
    body=std::move(buffer.body);return true;
}
}
bool validQuarkSession(const std::string& session) {
    if(session.empty()||session.size()>sessionLimit)return false;
    std::size_t start=0;unsigned count=0;
    while(start<session.size()){
        auto end=session.find('\n',start);
        if(end==std::string::npos||!validRecord(session.substr(start,end-start)))return false;
        start=end+1;if(++count>64)return false;
    }
    return count>0;
}
std::string filterQuarkSession(const std::vector<std::string>& records) {
    std::string out;std::set<std::string> seen;
    for(const auto& line:records){
        if(!validRecord(line)||!seen.insert(line).second)continue;
        if(seen.size()>64||line.size()+1>sessionLimit-out.size())return {};
        out+=line;out+='\n';
    }
    return out;
}
// Protocol observed in Piz-liu/switch-cloud-quark, MIT, commit 992ca33.
// These are service-issued QR sessions requiring explicit confirmation in Quark.
std::string parseQrToken(const std::string& body) {
    if(body.size()>limit)return {};
    try{auto doc=Json::parse(body,nullptr,false);return status(doc)==2000000?member(doc,"token"):std::string{};}catch(...){return {};}
}
QrPoll parseQrPoll(const std::string& body,std::string& ticket) {
    ticket.clear();if(body.size()>limit)return QrPoll::Invalid;
    try {
        const auto doc=Json::parse(body,nullptr,false);
        const auto s=status(doc);
        if(s==50004001)return QrPoll::Waiting;
        if(s==50004002||s==50004003||s==50004004)return QrPoll::Rejected;
        if(s==2000000){ticket=member(doc,"service_ticket");if(!ticket.empty())return QrPoll::Confirmed;}
    }catch(...){}
    return QrPoll::Invalid;
}
std::string quarkQrUrl(const std::string& token) {
    if(!printable(token,1024))return {};
    return "https://su.quark.cn/4_eMHBJ?token="+encode(token)+
        "&client_id=532&ssb=weblogin&uc_param_str=&uc_biz_str=S%3Acustom%7COPT%3ASAREA%400%7COPT%3AIMMERSIVE%401%7COPT%3ABACK_BTN_STYLE%400";
}
QrLoginResult quarkQrLogin(const std::atomic<bool>& cancel,const std::function<void(const std::string&)>& onQr) {
    QrLoginResult result;
    if(cancel.load()){result.error="登录已取消";return result;}
    try{
        std::unique_ptr<CURL,decltype(&curl_easy_cleanup)> handle(curl_easy_init(),curl_easy_cleanup);
        if(!handle){result.error="无法初始化认证网络";return result;}
        std::string body;
        const std::string tokenUrl=std::string(loginBase)+"getTokenForQrcodeLogin?client_id=532&v=1.2&request_id="+requestId();
        if(!get(handle.get(),tokenUrl,cancel,body,result.error))return result;
        const auto token=parseQrToken(body);
        if(token.empty()){result.error="二维码接口返回无法识别的响应";return result;}
        onQr(quarkQrUrl(token));
        const auto expires=Clock::now()+std::chrono::minutes(5);
        while(!cancel.load()&&Clock::now()<expires) {
            for(int i=0;i<20&&!cancel.load()&&Clock::now()<expires;++i)
#ifdef NTREAM_SWITCH
                svcSleepThread(100000000);
#else
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
#endif
            if(cancel.load()||Clock::now()>=expires)break;
            const std::string pollUrl=std::string(loginBase)+"getServiceTicketByQrcodeToken?client_id=532&v=1.2&token="+encode(token)+"&request_id="+requestId();
            if(!get(handle.get(),pollUrl,cancel,body,result.error))return result;
            std::string ticket;
            const auto poll=parseQrPoll(body,ticket);
            if(poll==QrPoll::Waiting)continue;
            if(poll!=QrPoll::Confirmed){result.error=poll==QrPoll::Rejected?"二维码已失效或授权被拒绝":"扫码状态无法识别";return result;}
            if(Clock::now()>=expires){result.error="二维码已过期";return result;}
            if(!get(handle.get(),"https://pan.quark.cn/account/info?st="+encode(ticket)+"&lw=scan",cancel,body,result.error))return result;
            curl_slist* cookies=nullptr;
            if(curl_easy_getinfo(handle.get(),CURLINFO_COOKIELIST,&cookies)!=CURLE_OK){result.error="无法读取账号会话";return result;}
            std::unique_ptr<curl_slist,decltype(&curl_slist_free_all)> jar(cookies,curl_slist_free_all);
            std::vector<std::string> records;
            for(auto* node=cookies;node;node=node->next)if(node->data)records.emplace_back(node->data);
            result.session=filterQuarkSession(records);
            if(!validQuarkSession(result.session)){result.session.clear();result.error="授权后未获得适用网盘的会话";}
            return result; // The caller must validate the actual root directory before saving.
        }
        result.error=cancel.load()?"登录已取消":"二维码已过期";
    }catch(...){result.session.clear();result.error="扫码认证处理失败";}
    return result;
}
}
