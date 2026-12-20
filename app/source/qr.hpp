#pragma once
#include <ntream/search.hpp>
#include <string>
#include <vector>
enum class QrDecodeState { InvalidImage, AllocationFailed, NotFound, DecodeFailed, UnsupportedPayload, Success };
std::vector<ntream::DetailLink> decodeShareQr(const std::string& body, QrDecodeState* state=nullptr);
