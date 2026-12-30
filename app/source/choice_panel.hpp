#pragma once
#include "ui.hpp"
struct ChoicePanel {
    enum Kind {None,Upgrade,Check,Checking,Folders,Search,Select,Library,Group,Settings,Storage,Filter,ClearRecent,ClearLogs,Info,ConfirmPackage};
    Kind kind=None;
    int index=0;
    std::string title,help;
    std::vector<std::string> options;
    void open(Kind k,std::string caption,std::vector<std::string> items,std::string hint="A 确认    B 返回"){
        kind=k;index=0;title=std::move(caption);options=std::move(items);help=std::move(hint);
    }
    int first()const{return index/8*8;}
    int input(u64 keys,bool tap,int x,int y){
        if((keys&HidNpadButton_B)||(tap&&(x<260||x>=1020||y<58||y>=662))){kind=None;return -1;}
        const int count=int(options.size());
        if(keys&HidNpadButton_Up)--index;
        if(keys&HidNpadButton_Down)++index;
        if(keys&HidNpadButton_ZL)index-=8;
        if(keys&HidNpadButton_ZR)index+=8;
        if(tap&&y>=592){index+=x>640?8:-8;}
        index=std::clamp(index,0,std::max(0,count-1));
        if(tap&&y>=142&&y<590){
            const int i=first()+(y-142)/56;
            if(i<count){index=i;return i;}
        }
        return count&&(keys&HidNpadButton_A)?index:-1;
    }
    void draw(SearchUi& ui){
        ui.begin();ui.rect(0,0,1280,720,ntream::theme::backdrop);
        ui.dialog({260,58,760,604});
        ui.dialogTitle(292,84,688,title,6);
        for(int i=first();i<int(options.size())&&i<first()+8;++i){
            int y=142+(i-first())*56;
            ui.row(284,y,712,50,index==i);
            ui.filename(304,y+12,options[i],19,index==i?ntream::theme::accent:ntream::theme::textPrimary,672);
        }
        ui.text(298,608,help,16,ntream::theme::textSecondary,500);
        if(options.size()>8)ui.text(790,608,"‹   "+std::to_string(first()/8+1)+" / "+std::to_string((options.size()+7)/8)+"   ›",17,ntream::theme::accent,178,true);
        ui.end();
    }
};
