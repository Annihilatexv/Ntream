#pragma once
#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace ntream {
// Session contains only original scoped Netscape cookie records, never a manual Cookie header.
bool validQuarkSession(const std::string& session);
std::string filterQuarkSession(const std::vector<std::string>& records);
enum class QrPoll { Waiting, Confirmed, Rejected, Invalid };
std::string parseQrToken(const std::string& body);
QrPoll parseQrPoll(const std::string& body, std::string& ticket);
std::string quarkQrUrl(const std::string& token);
struct QrLoginResult {
    std::string session, error;
    bool ok() const { return error.empty() && !session.empty(); }
};
// onQr is called once from the worker. No token, ticket, or response is logged.
QrLoginResult quarkQrLogin(const std::atomic<bool>& cancel,
                          const std::function<void(const std::string&)>& onQr);
}
