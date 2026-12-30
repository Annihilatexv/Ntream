// Native panels share the same touch hit boxes and controller navigation.
auto openLibrary=[&]{
    std::vector<std::string> rows={"全部收藏","最近浏览","已安装","为选中游戏分类","清空最近浏览","想要下载","正在游玩","已通关"};
    for(const auto& item:profileData.categories)
        if(std::find(rows.begin(),rows.end(),item.second)==rows.end())rows.push_back(item.second);
    panel.open(ChoicePanel::Library,"我的收藏与历史",rows);
};
auto openPreferences=[&]{
    auto on=[](bool v){return v?"    开启":"    关闭";};
    panel.open(ChoicePanel::Settings,"偏好与诊断",{
        std::string("跨启动恢复浏览位置")+on(profileData.remember),
        std::string("记录最近浏览")+on(profileData.history),
        std::string("安装完成提醒")+on(profileData.installAlerts),
        "清空最近浏览","存储空间","导出故障报告（不含链接及账号）","查看安装记录"});
};
auto openStorage=[&]{
    storageReport=downloads.storageSummary();
    const auto free=sdAvailableBytes(true);
    panel.open(ChoicePanel::Storage,"存储空间",{
        free<0?"SD 空间不可用":"SD 可用 "+formatDownloadBytes(free)+"  /  "+formatDownloadBytes(sdTotalBytes),
        storageReport,"扫描安装包、重复文件和未关联分段",
        "清理封面缓存   ·   "+formatDownloadBytes(cacheBytes),
        "清理七天前的诊断日志   ·   总计 "+formatDownloadBytes(storage_report::logs(false).first)},
        "分段和临时文件仅检查，不自动删除");
};
if(panel.kind!=ChoicePanel::None){
    if(buttons&HidNpadButton_Plus)break;
    auto kind=panel.kind;
    int choice=panel.input(buttons,newTouch,touchX,touchY);
    if(panel.kind==ChoicePanel::Select&&(buttons&HidNpadButton_X)&&panel.index<5){
        previewType=panel.index;previewCursor=0;previewNames={};shareHint.clear();panel.kind=ChoicePanel::None;choice=-1;
    }
    if(panel.kind==ChoicePanel::Search&&(buttons&HidNpadButton_X)&&panel.index>=3){
        profileData.searches.erase(profileData.searches.begin()+panel.index-3);
        profileData.save();searchPanel();choice=-1;
    }
    if(choice>=0){
        panel.kind=ChoicePanel::None;
        if(kind==ChoicePanel::Folders){
            shareDirPath.clear();
            if(choice>0&&std::size_t(choice)<=profileData.folders.size()){
                const auto& folder=profileData.folders[choice-1];
                ntream::CloudEntry entry;entry.name=folder.second;entry.id=folder.first;entry.directory=true;
                if(entry.id!="0")shareDirPath.push_back(entry);
            }
            shareDirSelected=0;requestShareDir(1);
        }else if(kind==ChoicePanel::Search){
            if(choice==0)openSearchKeyboard();
            else if(choice==1){localSearch=!localSearch;searchPanel();panel.index=1;}
            else if(choice==2){profileData.searches.clear();profileData.save();searchPanel();}
            else runSearch(profileData.searches.at(choice-3));
        }else if(kind==ChoicePanel::Select){
            if(choice<6){smartMode=choice%5;smartSelect(choice==5);}
            else {std::fill(shareJob.selected.begin(),shareJob.selected.end(),choice==6);shareHint.clear();}
        }else if(kind==ChoicePanel::Library){
            if(choice==4)panel.open(ChoicePanel::ClearRecent,"清空最近浏览？",{"保留记录","确认清空"});
            else if(choice==3){
                if(selected<games.size()&&favorites::has(favoriteGames,games[selected]))
                    panel.open(ChoicePanel::Group,"设置收藏分类",{"想要下载","正在游玩","已通关","自定义分类","移出分类"});
                else panel.open(ChoicePanel::Info,"收藏分类",{"请先选中已收藏的游戏"});
            }else{
                if(!favoritesOnly)toggleFavoritesView();
                collectionView=choice<3?choice:3;category=panel.options[choice];
                games.clear();selected=0;recompute();
            }
        }else if(kind==ChoicePanel::Group&&selected<games.size()){
            std::string label=choice==4?"":panel.options[choice];
            bool ok=true;
            if(choice==3){
                ok=false;SwkbdConfig keyboard;
                if(R_SUCCEEDED(swkbdCreate(&keyboard,0))){
                    swkbdConfigMakePresetDefault(&keyboard);swkbdConfigSetStringLenMax(&keyboard,24);
                    char name[128]={};ok=R_SUCCEEDED(swkbdShow(&keyboard,name,sizeof(name)))&&name[0];
                    swkbdClose(&keyboard);label=name;
                }
            }
            if(ok){
                for(const auto& item:games[selected].listings){
                    if(label.empty())profileData.categories.erase(item.pageUrl);
                    else profileData.categories[item.pageUrl]=label;
                }
                profileData.save();recompute();
            }
        }else if(kind==ChoicePanel::ClearRecent&&choice==1){
            if(favorites::save({},recentPath)){
                recentGames.clear();if(favoritesOnly)recompute();
            }else panel.open(ChoicePanel::Info,"保存失败",{"请检查 SD 卡"});
        }else if(kind==ChoicePanel::Settings){
            if(choice<3){
                auto& value=choice==0?profileData.remember:choice==1?profileData.history:profileData.installAlerts;
                value=!value;profileData.save();openPreferences();panel.index=choice;
            }else if(choice==3)panel.open(ChoicePanel::ClearRecent,"清空最近浏览？",{"保留记录","确认清空"});
            else if(choice==4)openStorage();
            else if(choice==5){
                std::ofstream out("sdmc:/switch/Ntream/report.txt");
                out<<"Ntream "<<Version<<"\nSD free "<<sdAvailableBytes(true)<<"\n"<<downloads.storageSummary()
                   <<"\nParallel "<<downloads.parallelLimit()<<"\nVerbose "<<verboseDownloads.load()<<"\n";
                out.close();settingsFeedback=out?"报告已保存至 switch/Ntream/report.txt":"报告写入失败";
            }else {switchSidebarTab(2);downloads.input(HidNpadButton_StickRDown,false,0,0);}
        }else if(kind==ChoicePanel::Storage){
            if(choice==2)panel.open(ChoicePanel::Info,"存储检查",downloads.storageItems(),"仅供核对   ZL/ZR 翻页    B 返回");
            else if(choice==3){settingRow=5;confirmClear=true;}
            else if(choice==4)panel.open(ChoicePanel::ClearLogs,"清理超过七天的下载日志？",{"保留日志","确认清理"});
            else openStorage();
        }else if(kind==ChoicePanel::ClearLogs&&choice==1){
            settingsFeedback="已清理 "+std::to_string(storage_report::logs(true).second)+" 个日志";
        }else if(kind==ChoicePanel::Filter){
            searchFilter=choice?panel.options[choice]:"";selected=0;recompute();
        }
    }
    touchHeld=touching;dirty=true;
    if(panel.kind!=ChoicePanel::None)panel.draw(ui);
    svcSleepThread(16000000);continue;
}
if(!settingsOpen&&!downloads.open()&&!detail&&!filterOpen&&!loginOpen&&!pageJumpOpen){
    if(buttons&HidNpadButton_StickR){searchPanel();buttons=0;}
    if(buttons&HidNpadButton_StickRDown){openLibrary();buttons=0;}
    if(mode==BrowseMode::Search&&(buttons&HidNpadButton_StickRUp)){
        std::vector<std::string> rows={"全部","已收藏","已安装","有更新","支持中文","最近更新"};
        for(const auto& src:sources)rows.push_back("来源 · "+src.name);
        panel.open(ChoicePanel::Filter,"筛选搜索结果",rows);buttons=0;
    }
}
