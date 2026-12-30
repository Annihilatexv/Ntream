#pragma once
#include <nlohmann/json.hpp>
#include <string>
namespace ntream::settings {
inline bool validSettings(const std::string& body){
    if(body.empty()||body.size()>1024)return false;
    const auto doc=nlohmann::json::parse(body,nullptr,false);
    if(!doc.is_object() || !doc.contains("theme") ||
       (doc["theme"]!="light" && doc["theme"]!="dark"))return false;
    for(auto key:{"shareGrid","cloudGrid","motion","compact","hd","verbose","notify"})
        if(doc.contains(key)&&!doc[key].is_boolean())return false;
    if(doc.contains("source")&&!doc["source"].is_string())return false;
    return !doc.contains("parallelDownloads") || (doc["parallelDownloads"].is_number_integer() &&
           doc["parallelDownloads"]>=1 && doc["parallelDownloads"]<=5);
}
}
