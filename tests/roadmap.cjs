const read=p=>require('fs').readFileSync('app/source/'+p,'utf8'),check=(ok,msg)=>{if(!ok)throw Error(msg)}
const main=read('main.cpp')
check(!main.includes('shareMenuOpen')&&main.includes('openShareMenu(row.shareIndex)'),'direct sharing')
check(read('settings.hpp').includes('settings.bak')&&read('settings.hpp').includes('verboseDownloads'),'backup and diagnostic toggle')
const cloud=read('cloud_ui.hpp')
check(cloud.includes('Menu::Account')&&!cloud.includes('"清除选择","退出登录"'),'account actions')
check(cloud.includes('filterPage(')&&cloud.includes('搜索本页'),'page search')
check(main.includes('smartSelect')&&main.includes('syncParents'),'share selection')
