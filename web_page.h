#pragma once

// Web front-end page. Kept in a header so the Arduino .ino prototype
// preprocessor does not try to parse the JavaScript as C++.
const char PAGE_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="zh-CN"><head>
<meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP32-S3 双模式桥接器</title>
<style>
*{margin:0;padding:0;box-sizing:border-box}
body{font-family:'Segoe UI',Arial,sans-serif;background:linear-gradient(135deg,#1a1a2e,#16213e);min-height:100vh;color:#eee}
.container{max-width:1100px;margin:0 auto;padding:20px}
h1{text-align:center;margin-bottom:24px;color:#00d4ff;font-size:22px}
h3{margin-bottom:14px;color:#00d4ff;font-size:16px}
h4{margin:14px 0 8px;font-size:14px;color:#9ad}
.card{background:rgba(255,255,255,.07);border-radius:14px;padding:18px;margin-bottom:18px}
.mode-switch{display:flex;justify-content:center;gap:16px;margin-bottom:22px;flex-wrap:wrap}
.mode-btn{padding:12px 28px;font-size:16px;border:none;border-radius:26px;cursor:pointer;background:#2c3e50;color:#ecf0f1;transition:.2s}
.mode-btn.printer.active{background:#27ae60;box-shadow:0 0 14px #27ae60}
.mode-btn.remote.active{background:#e67e22;box-shadow:0 0 14px #e67e22}
.status-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(150px,1fr));gap:12px}
.status-item{background:rgba(0,0,0,.3);padding:12px;border-radius:10px}
.status-label{font-size:12px;color:#9aa}
.status-value{font-size:16px;font-weight:700;margin-top:3px;word-break:break-all}
.modifier-row{display:flex;gap:10px;margin-bottom:14px;flex-wrap:wrap}
.modifier{background:#34495e;padding:10px 16px;border-radius:8px;cursor:pointer;user-select:none}
.modifier.active{background:#e67e22}
.text-input{display:flex;gap:10px;margin-bottom:14px}
.text-input input{flex:1}
input{padding:9px;border-radius:6px;border:1px solid #555;background:#2c3e50;color:#fff}
button{padding:8px 14px;border:none;border-radius:6px;cursor:pointer;background:#3498db;color:#fff}
button.danger{background:#e74c3c}
button.ghost{background:#7f8c8d}
.keyboard{display:grid;grid-template-columns:repeat(10,1fr);gap:7px}
.key{background:#2c3e50;padding:11px 4px;text-align:center;border-radius:7px;cursor:pointer;font-size:14px}
.key:active{background:#e67e22}
.key.wide{grid-column:span 2}
table{width:100%;border-collapse:collapse;font-size:13px}
th,td{padding:6px;text-align:left;border-bottom:1px solid #333}
td button{padding:4px 10px;font-size:12px}
@media(max-width:760px){.keyboard{grid-template-columns:repeat(5,1fr)}}
</style></head><body><div class="container">
<h1>🔌 ESP32-S3 双模式桥接器 v6.0</h1>

<div class="mode-switch">
  <button class="mode-btn printer" id="btnPrinter" onclick="switchMode('printer')">🖨️ 打印模式</button>
  <button class="mode-btn remote" id="btnRemote" onclick="switchMode('remote')">🎮 远控模式</button>
</div>

<div class="card"><h3>📊 系统状态</h3><div class="status-grid">
  <div class="status-item"><div class="status-label">工作模式</div><div class="status-value" id="stMode">-</div></div>
  <div class="status-item"><div class="status-label">打印机</div><div class="status-value" id="stPrinter">-</div></div>
  <div class="status-item"><div class="status-label">蓝牙键盘</div><div class="status-value" id="stBle">-</div></div>
  <div class="status-item"><div class="status-label">IP 地址</div><div class="status-value" id="stIp">-</div></div>
  <div class="status-item"><div class="status-label">WiFi</div><div class="status-value" id="stSsid">-</div></div>
  <div class="status-item"><div class="status-label">空闲内存</div><div class="status-value" id="stHeap">-</div></div>
  <div class="status-item"><div class="status-label">打印转发</div><div class="status-value" id="stPrint">-</div></div>
</div></div>

<div class="card"><h3>🖨️ 打印模式</h3>
  <p style="font-size:14px;line-height:1.8">RAW 端口：<strong>9100</strong><br>
  Windows：控制面板 → 设备和打印机 → 添加打印机 → 本地打印机 → 创建新端口 → Standard TCP/IP Port → 输入本机 IP，端口 9100 → 选打印机驱动。</p>
</div>

<div class="card"><h3>🎮 远控模式</h3>
  <p style="font-size:13px;color:#9aa;margin-bottom:12px">电脑蓝牙搜索并配对 <strong>ESP32 Remote</strong>，然后使用下面的虚拟键盘。</p>
  <div class="modifier-row">
    <div class="modifier" id="mod_ctrl" onclick="toggleModifier('ctrl')">Ctrl</div>
    <div class="modifier" id="mod_alt" onclick="toggleModifier('alt')">Alt</div>
    <div class="modifier" id="mod_shift" onclick="toggleModifier('shift')">Shift</div>
    <div class="modifier" id="mod_gui" onclick="toggleModifier('gui')">Win</div>
  </div>
  <div class="text-input">
    <input type="text" id="textInput" placeholder="输入文本后点发送">
    <button onclick="sendText()">发送</button>
  </div>
  <div class="keyboard" id="kbMain"></div>
  <h4>🎵 媒体控制</h4>
  <div class="keyboard" id="kbMedia"></div>
</div>

<div class="card"><h3>📶 WiFi 管理</h3>
  <div style="display:flex;gap:10px;margin-bottom:12px;flex-wrap:wrap">
    <button onclick="scanWifi()">扫描 WiFi</button>
    <button class="danger" onclick="clearWifi()">清空已保存</button>
  </div>
  <div id="wifiList">点击“扫描 WiFi”开始</div>
  <hr style="border-color:#333;margin:14px 0">
  <div style="display:flex;gap:10px;flex-wrap:wrap">
    <input type="text" id="newSsid" placeholder="SSID">
    <input type="password" id="newPwd" placeholder="密码">
    <button onclick="addWifi()">添加并重启</button>
  </div>
</div>

<div class="card"><button class="danger" onclick="reboot()">🔄 重启设备</button></div>
</div>

<script>
let ws=null;
function connectWS(){
  ws=new WebSocket('ws://'+location.hostname+':81');
  ws.onopen=()=>console.log('WS connected');
  ws.onclose=()=>setTimeout(connectWS,3000);
}
function sendCmd(o){ if(ws&&ws.readyState===1) ws.send(JSON.stringify(o)); }
function sendChar(c){ sendCmd({type:'char',char:c}); }
function sendKey(k){ sendCmd({type:'key',key:k}); }
function sendMedia(m){ sendCmd({type:'media',media:m}); }
function sendText(){
  const el=document.getElementById('textInput');
  if(el.value){ sendCmd({type:'text',text:el.value}); el.value=''; }
}
function toggleModifier(m){
  const el=document.getElementById('mod_'+m);
  const on=el.classList.toggle('active');
  sendCmd({type:'modifier',modifier:m,pressed:on});
}
function switchMode(m){ fetch('/api/mode?mode='+m).then(()=>setTimeout(()=>location.reload(),600)); }
function reboot(){ if(confirm('确定重启设备？')) fetch('/api/reboot'); }
function addWifi(){
  const s=document.getElementById('newSsid').value;
  const p=document.getElementById('newPwd').value;
  if(!s) return;
  fetch('/api/wifi/add',{method:'POST',headers:{'Content-Type':'application/json'},
    body:JSON.stringify({ssid:s,password:p})}).then(()=>{alert('已保存，正在重启');location.reload();});
}
function clearWifi(){ if(confirm('清空所有已保存 WiFi？')) fetch('/api/wifi/clear').then(()=>location.reload()); }
function scanWifi(){
  const box=document.getElementById('wifiList');
  box.textContent='扫描中…';
  fetch('/api/networks').then(r=>r.json()).then(list=>{
    if(!Array.isArray(list)||list.length===0){ box.textContent='未发现网络'; return; }
    let h='<table><tr><th>SSID</th><th>信号</th><th>操作</th></tr>';
    list.forEach(n=>{
      const ssid=String(n.ssid||'').replace(/</g,'&lt;');
      h+='<tr><td>'+ssid+'</td><td>'+n.rssi+' dBm</td>'+
         '<td><button onclick="connectWifi(this.dataset.ssid)" data-ssid="'+ssid+'">连接</button></td></tr>';
    });
    box.innerHTML=h+'</table>';
  }).catch(()=>{ box.textContent='扫描失败'; });
}
function connectWifi(ssid){
  const p=prompt('请输入 '+ssid+' 的密码：');
  if(p===null) return;
  fetch('/api/wifi/add',{method:'POST',headers:{'Content-Type':'application/json'},
    body:JSON.stringify({ssid:ssid,password:p})}).then(()=>{alert('已保存，正在重启');});
}
const keysLower='qwertyuiopasdfghjklzxcvbnm'.split('');
const keysFunc=[['space','space','wide'],['enter','enter','wide'],['tab','tab',''],['esc','esc',''],
  ['backspace','⌫',''],['del','del',''],['up','↑',''],['down','↓',''],['left','←',''],['right','→','']];
(function buildKeyboard(){
  const kb=document.getElementById('kbMain');
  let h='';
  for(let i=1;i<=9;i++) h+='<div class="key" onclick="sendChar(\''+i+'\')">'+i+'</div>';
  h+='<div class="key" onclick="sendChar(\'0\')">0</div>';
  keysLower.forEach(c=>{ h+='<div class="key" onclick="sendChar(\''+c+'\')">'+c+'</div>'; });
  keysFunc.forEach(k=>{ h+='<div class="key '+k[2]+'" onclick="sendKey(\''+k[0]+'\')">'+k[1]+'</div>'; });
  kb.innerHTML=h;
  const media=[['volup','🔊+'],['voldown','🔉-'],['mute','🔇'],['playpause','⏯'],['next','⏭'],['prev','⏮']];
  document.getElementById('kbMedia').innerHTML=media.map(m=>'<div class="key" onclick="sendMedia(\''+m[0]+'\')">'+m[1]+'</div>').join('');
})();
function refreshStatus(){
  fetch('/api/status').then(r=>r.json()).then(d=>{
    document.getElementById('stMode').textContent = d.mode==='printer'?'🖨️ 打印模式':'🎮 远控模式';
    document.getElementById('stPrinter').textContent = (d.usb_host_supported===false) ? '不支持（该芯片无 USB Host）' : (d.printer_ready?'已连接':'未连接');
    document.getElementById('stBle').textContent = d.ble_connected?'已连接':'等待配对';
    document.getElementById('stIp').textContent = d.ip;
    document.getElementById('stSsid').textContent = d.ssid;
    document.getElementById('stHeap').textContent = d.heap+' B';
    const fmt=b=>b>=1048576?(b/1048576).toFixed(2)+' MB':(b>=1024?(b/1024).toFixed(1)+' KB':b+' B');
    const cur = d.job_active ? ('进行中 '+fmt(d.job_bytes||0)) : ('本次 '+(d.last_job_bytes?fmt(d.last_job_bytes):'0'));
    const err = d.job_errors ? (' / 失败 '+d.job_errors) : '';
    document.getElementById('stPrint').textContent = cur + ' · 累计 ' + fmt(d.printed_total||0) + err;
    document.getElementById('btnPrinter').classList.toggle('active', d.mode==='printer');
    document.getElementById('btnRemote').classList.toggle('active', d.mode==='remote');
  }).catch(()=>{});
}
window.onload=()=>{ connectWS(); refreshStatus(); setInterval(refreshStatus,3000); };
</script></body></html>)HTML";
