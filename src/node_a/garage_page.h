// garage_page.h - The fixed parts of the garage Wi-Fi web page: its look and
// its script (docs/wifi_service.md "The page"). garage_wifi.cpp fills in the
// rest. No outside files: the browser has no internet on the car's hotspot.
#pragma once

namespace garage_page {

constexpr const char* kStyle =
    "<style>body{font-family:system-ui,sans-serif;margin:0 auto;padding:1em;max-width:44em;"
    "line-height:1.45;color:#1d1d1f;background:#f3f3f5}"
    "h1{font-size:1.5em;margin:.2em 0}h2{font-size:1.15em;margin:0 0 .5em}"
    "section{background:#fff;border:1px solid #d9d9de;border-radius:10px;padding:1em;margin:1em 0}"
    "table{border-collapse:collapse;width:100%}td,th{padding:.45em .3em;"
    "border-bottom:1px solid #e3e3e8;text-align:left}"
    "button,input{font:inherit}button{padding:.5em 1.1em;border:1px solid #888;"
    "border-radius:6px;background:#fff;cursor:pointer}"
    "button.go{background:#17652b;border-color:#17652b;color:#fff}"
    "button:disabled{background:#ddd;border-color:#ccc;color:#666;cursor:default}"
    ".note{background:#ffefc2;border-radius:6px;padding:.6em .8em}.muted{color:#5c5c63}"
    "input[type=file]{max-width:100%}details{margin:.8em 0 0}summary{cursor:pointer}"
    "li{margin:.3em 0}</style>";

// Reads the chosen file in the browser: which board it is for, when it was
// built, and whether it is worth sending. A help only: the boards check
// everything again themselves. The record layout is lib/p914_ota
// ota_image.h; its marker is split here so this text is never taken for one.
// `run` (this board's build), `older` (older builds allowed) and `haskey` are
// set by the page before this script.
constexpr const char* kScript =
    "<script>var B={'p914-node-a':['a','Engine node'],'p914-node-b':['b','Dash'],"
    "'p914-node-e':['e','Knock node']},T=null;"
    "function $(i){return document.getElementById(i);}"
    "function when(t){return new Date(t*1000).toLocaleString([],{dateStyle:'medium',"
    "timeStyle:'short'});}"
    "function say(t){$('msg').textContent=t;}"
    "function look(){var f=$('fw').files[0];T=null;$('go').disabled=true;$('go').textContent='Install';say('');if(!f)return;"
    "var r=new FileReader();r.onerror=function(){say('The browser could not read that file. "
    "Choose it again.');};"
    "r.onload=function(){if($('fw').files[0]!==f)return;"
    "var u=new Uint8Array(r.result),m='P914-IMAGE-'+'REC.\\x01',n=u.length,at=-1,i,j,s='';"
    "for(i=0;i+64<=n&&at<0;i++){for(j=0;j<16&&u[i+j]===m.charCodeAt(j);j++);if(j===16)at=i;}"
    "if(at<0){say('That is not a board update file. Choose one from the updates folder.');return;}"
    "for(i=at+16;i<at+40&&u[i];i++)s+=String.fromCharCode(u[i]);"
    "var b=B[s],t=new DataView(r.result).getUint32(at+52,true);"
    "if(!b){say('That file is for a board that is not updated over Wi-Fi.');return;}"
    "if(u[n-512]!==48||u[n-1]!==0){say('That file is not signed, so the board would refuse it. "
    "Choose the one from the updates folder.');return;}"
    "var d=b[1]+' update, built '+when(t)+'.';"
    "if(b[0]==='a'&&!haskey){say(d+' This board cannot take it yet: see the note above.');return;}"
    "if(b[0]==='a'&&t<=run&&!older){say(d+' The engine node already runs '+"
    "(t===run?'this exact build.':'a newer build.')+' Build node_a again, then choose the new "
    "file.');return;}"
    "T=b;say(d);$('go').textContent='Install on '+(b[0]==='b'?'the dash':'the '+"
    "b[1].toLowerCase());$('go').disabled=false;};r.readAsArrayBuffer(f);}"
    "function send(){var f=$('fw').files[0];if(!f||!T)return;$('go').disabled=true;"
    "$('fw').disabled=true;var x=new XMLHttpRequest();"
    "x.upload.onprogress=function(e){if(e.lengthComputable)say(e.loaded<e.total?"
    "'Sending: '+Math.round(100*e.loaded/e.total)+'%. Keep this page open.':"
    "'Sent. Checking the file...');};"
    "x.onload=function(){say(x.responseText);setTimeout(function(){location.href='/';},1500);};"
    "x.onerror=function(){say('The connection dropped, so nothing was installed. Check that you "
    "are still on the car\\'s Wi-Fi, then reload this page.');$('fw').disabled=false;"
    "$('go').disabled=false;};"
    "x.open('POST','/ota?node='+T[0]);x.send(f);say('Sending...');}"
    "document.querySelectorAll('[data-t]').forEach(function(e){"
    "e.textContent=when(+e.getAttribute('data-t'));});"
    "if($('fw')){$('fw').onchange=look;$('go').onclick=send;look();}</script>";

}  // namespace garage_page
