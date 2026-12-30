const read=p=>require('fs').readFileSync('app/source/'+p,'utf8'),check=(ok,msg)=>{if(!ok)throw Error(msg)}
const main=read('main.cpp')
check(!main.includes('shareMenuOpen')&&main.includes('openShareMenu(row.shareIndex)'),'direct sharing')
