#pragma once
#include <cstddef>
#include <cstdint>
using Result = std::uint32_t;
inline bool R_SUCCEEDED(Result value) { return value == 0; }
inline bool R_FAILED(Result value) { return value != 0; }
struct WebCommonConfig {};
struct WebCommonReply {};
enum WebExitReason { WebExitReason_ExitButton = 0, WebExitReason_BackButton = 1,
    WebExitReason_Requested = 2, WebExitReason_LastUrl = 3, WebExitReason_ErrorDialog = 7 };
enum WebLeftStickMode { WebLeftStickMode_Pointer = 0 };
Result webPageCreate(WebCommonConfig*, const char*);
Result webConfigSetWhitelist(WebCommonConfig*, const char*);
Result webConfigSetCallbackUrl(WebCommonConfig*, const char*);
Result webConfigSetFooter(WebCommonConfig*, bool);
Result webConfigSetPointer(WebCommonConfig*, bool);
Result webConfigSetLeftStickMode(WebCommonConfig*, WebLeftStickMode);
Result webConfigShow(WebCommonConfig*, WebCommonReply*);
Result webReplyGetExitReason(WebCommonReply*, WebExitReason*);
Result webReplyGetLastUrl(WebCommonReply*, char*, std::size_t, std::size_t*);
