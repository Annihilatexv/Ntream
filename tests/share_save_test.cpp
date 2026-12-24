#include <ntream/share_save.hpp>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>

using namespace ntream;

namespace {
void check(bool ok, const char* label) {
    if (!ok) {
        std::fprintf(stderr, "FAIL %s\n", label);
        std::abort();
    }
    std::puts(label);
}
}

int main() {
    // Share URL parsing.
    const auto ref = parseQuarkShareUrl("https://pan.quark.cn/s/AbC_123?pwd=A1b2#/list/share/xyz");
    check(ref.pwdId == "AbC_123" && ref.passcode == "A1b2", "parse Quark share URL with passcode");
    check(parseQuarkShareUrl("https://pan.quark.cn/s/abc").pwdId == "abc" &&
          parseQuarkShareUrl("https://pan.quark.cn/s/abc").passcode.empty(), "public share without passcode");
    check(parseQuarkShareUrl("http://pan.quark.cn/s/abc?pwd=1234").pwdId.empty(), "reject insecure scheme");
    check(parseQuarkShareUrl("https://pan.quark.cn.evil/s/abc?pwd=1234").pwdId.empty(), "reject spoofed host");
    check(parseQuarkShareUrl("https://pan.quark.cn/s/abc?pwd=bad!code").pwdId.empty(), "reject invalid passcode");
    check(parseQuarkShareUrl("https://pan.quark.cn/s/abc?pwd=12345678901234567").pwdId.empty(), "reject long passcode");

    // Request constructors.
    check(quarkShareTokenUrl() == "https://drive-h.quark.cn/1/clouddrive/share/sharepage/token?pr=ucpro&fr=pc",
          "share token URL");
    check(quarkShareTokenBody("abc", "1234").find("\"passcode\":\"1234\"") != std::string::npos &&
          quarkShareTokenBody("abc", "").find("\"passcode\":\"\"") != std::string::npos &&
          quarkShareTokenBody("", "1234").empty(), "share token body");
    const auto detailUrl = quarkShareDetailUrl("abc", "a+b/c=", 2);
    check(detailUrl.find("pwd_id=abc") != std::string::npos &&
          detailUrl.find("stoken=a%2Bb%2Fc%3D") != std::string::npos &&
          detailUrl.find("_page=2") != std::string::npos, "share detail URL encodes stoken");
    check(quarkShareDetailUrl("abc", "", 1).empty() &&
          quarkShareDetailUrl("abc", "tok", 0).empty(), "reject invalid share detail URL");
    check(quarkShareSaveUrl() == "https://drive-h.quark.cn/1/clouddrive/share/sharepage/save?pr=ucpro&fr=pc",
          "share save URL");
    check(quarkTaskUrl("task123", 3).find("retry_index=3") != std::string::npos &&
          quarkTaskUrl("task123", 3).find("task_id=task123") != std::string::npos, "task poll URL");
    const auto saveAll = quarkShareSaveBody("abc", "tok", "0");
    check(saveAll.find("\"pdir_save_all\":true") != std::string::npos &&
          saveAll.find("\"fid_list\":[]") != std::string::npos, "save-all body");
    const auto saveFids = quarkShareSaveBody("abc", "tok", "0", {"fid1"}, {"tok1"});
    check(saveFids.find("\"pdir_save_all\":false") != std::string::npos &&
          saveFids.find("\"fid_token_list\":[\"tok1\"]") != std::string::npos, "explicit fid save body");

    // Token parsing.
    const auto nestedUrl=quarkShareDetailUrl("share1","token1",1,"folder1");
    check(nestedUrl.find("pdir_fid=folder1")!=std::string::npos,"share folder request retains source parent");
    const auto selection=quarkShareSaveBody("share1","token1","target1",{"child1"},{"token2"},"folder1");
    check(selection.find("\"pdir_fid\":\"folder1\"")!=std::string::npos &&
          selection.find("\"pdir_save_all\":false")!=std::string::npos &&
          selection.find("\"fid_list\":[\"child1\"]")!=std::string::npos,
          "selective save sends exact child and parent without full-share flag");
    bool auth = true;
    check(parseQuarkShareToken(R"({"status":200,"code":0,"data":{"stoken":"tok-123"}})", auth) == "tok-123" && !auth,
          "parse share token");
    auth = false;
    check(parseQuarkShareToken(R"({"status":401,"code":401})", auth).empty() && auth, "share token auth rejection");
    check(parseQuarkShareToken(R"({"status":200,"code":0,"data":{}})", auth).empty(), "share token missing");
    check(parseQuarkShareToken(R"({"status":200,"code":0,"data":{"stoken":"bad\n"}})", auth).empty(),
          "reject control chars in token");

    // Detail parsing.
    const auto detail = parseQuarkShareDetail(R"({
        "status":200,"code":0,
        "data":{
            "list":[
                {"fid":"fid_dir","file_name":"Folder","dir":true,"size":0},
                {"fid":"fid_file","file_name":"Game.nsz","dir":false,"size":12345,"share_fid_token":"sft1"}
            ],
            "metadata":{"_total":2}
        }})");
    check(detail.ok() && detail.entries.size() == 2 && detail.total == 2 &&
          detail.entries[0].directory && !detail.entries[1].directory &&
          detail.entries[1].bytes == 12345 && detail.entries[1].shareFidToken == "sft1",
          "parse share detail entries");
    check(!parseQuarkShareDetail(R"({"status":200,"code":0,"data":{"list":[
        {"fid":"same","file_name":"a.nsp","dir":false,"size":1},
        {"fid":"same","file_name":"b.nsp","dir":false,"size":1}]}})").ok(),
          "reject duplicate share fids");
    check(parseQuarkShareDetail(R"({"status":403,"code":403})").authRejected,
          "share detail auth rejection flag");

    // Save submit and task poll.
    const auto submit = parseQuarkSaveSubmit(R"({"status":200,"code":0,"data":{"task_id":"task_001"}})");
    check(submit.ok() && submit.taskId == "task_001", "parse save submit task id");
    check(!parseQuarkSaveSubmit(R"({"status":200,"code":0,"data":{}})").ok(), "reject missing task id");
    const auto refused = parseQuarkSaveSubmit(R"({"status":500,"code":12345})");
    check(!refused.ok() && refused.error.find("500") != std::string::npos &&
          refused.error.find("12345") != std::string::npos, "numeric service error only");

    QuarkSaveResult pending;
    check(!parseQuarkTaskStatus(R"({"status":200,"code":0,"data":{"status":1}})", pending) &&
          pending.error.empty(), "pending save task");
    QuarkSaveResult done;
    check(parseQuarkTaskStatus(R"({"status":200,"code":0,"data":{"status":2,
        "save_as":{"save_as_sum_num":3,"to_pdir_name":"来自：分享"}}})", done) &&
          done.savedCount == 3 && done.folderName == "来自：分享", "completed save task");
    QuarkSaveResult failed;
    check(!parseQuarkTaskStatus(R"({"status":200,"code":0,"data":{"status":3}})", failed) &&
          failed.error.find("3") != std::string::npos, "failed save task");
    QuarkSaveResult rejected;
    check(!parseQuarkTaskStatus(R"({"status":401,"code":401})", rejected) && rejected.authRejected,
          "task poll auth rejection");

    // Installable-name filter and post-transfer collection guards.
    check(isInstallableCloudName("Game.NSP") && isInstallableCloudName("update.nsz") &&
          isInstallableCloudName("dlc.XCI") && isInstallableCloudName("game.xcz") &&
          isInstallableCloudName("app.nro") && !isInstallableCloudName("readme.txt") &&
          !isInstallableCloudName(".nsp"), "installable cloud name filter");
    std::string collectError;
    check(collectQuarkInstallables("", "0", {}, nullptr, &collectError).empty() &&
          collectError.find("登录") != std::string::npos, "collection requires login");
    std::atomic<bool> cancelCollect{false};
    cancelCollect.store(true);
    check(collectQuarkInstallables(".quark.cn\tTRUE\t/\tTRUE\t0\tfixture\tdemo\n", "0",
                                   {}, &cancelCollect, &collectError).empty() &&
          collectError == "已取消", "collection cancel");
    check(collectQuarkInstallables(".quark.cn\tTRUE\t/\tTRUE\t0\tfixture\tdemo\n", "bad/id!",
                                   {}, nullptr, &collectError).empty() &&
          collectError.find("目标目录") != std::string::npos,
          "collection rejects invalid target folder");

    // No network request without a valid login session.
    std::atomic<bool> cancel{false};
    const auto noSession = saveQuarkShare("", "https://pan.quark.cn/s/abc?pwd=1234", "0", &cancel);
    check(!noSession.ok() && noSession.error.find("登录") != std::string::npos, "require login session");
    cancel.store(true);
    const auto cancelled = saveQuarkShare(".quark.cn\tTRUE\t/\tTRUE\t0\tfixture\tdemo\n",
                                          "https://pan.quark.cn/s/abc?pwd=1234", "0", &cancel);
    check(!cancelled.ok() && cancelled.error.find("取消") != std::string::npos, "cancel before request");

    std::puts("quark share save tests passed");
    return 0;
}
