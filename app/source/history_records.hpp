#pragma once
#include <nlohmann/json.hpp>
namespace history_records {
using Json=nlohmann::json;
constexpr std::size_t capacity=1536;
inline bool unpack(Json& doc){
    if(!doc.is_object()||!doc.contains("tasks")||!doc["tasks"].is_array()||doc["tasks"].size()>capacity)return false;
    auto schema=doc.value("schema",0);
    if(schema==1)return true;
    if(schema!=2||!doc.contains("completed")||!doc["completed"].is_array())return false;
    auto& pending=doc["tasks"];
    auto& completed=doc["completed"];
    if(pending.size()+completed.size()>capacity)return false;
    for(auto& item:completed){
        if(!item.is_object()||item.value("state","")!="complete")return false;
        pending.push_back(std::move(item));
    }
    std::sort(pending.begin(),pending.end(),[](const auto& a,const auto& b){return a.value("slot",capacity)<b.value("slot",capacity);});
    for(std::size_t i=0;i<pending.size();++i)if(pending[i].value("slot",capacity)!=i)return false;
    return true;
}
inline Json pack(Json rows,const std::string& directory,int limit){
    Json active=Json::array(),completed=Json::array();
    std::size_t slot=0;
    for(auto& row:rows){
        row["slot"]=slot++;
        auto& table=row.at("state")=="complete"?completed:active;
        table.push_back(std::move(row));
    }
    Json result={{"schema",2},{"subdir",directory},{"limit",limit}};
    result["tasks"]=std::move(active);result["completed"]=std::move(completed);
    return result;
}
}
