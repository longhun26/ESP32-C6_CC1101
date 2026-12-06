#pragma once

static const char WEB_UI_HTML[] = R"rawliteral(<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP32-C6 CC1101+PA RF Console</title>
<style>
:root{--bg:#0f172a;--card:#1e293b;--border:#334155;--text:#e2e8f0;--muted:#94a3b8;--accent:#38bdf8;--green:#22c55e;--red:#ef4444;--amber:#f59e0b}
*{box-sizing:border-box;margin:0;padding:0}
body{font-family:system-ui,-apple-system,sans-serif;background:var(--bg);color:var(--text);padding:16px;line-height:1.45}
.wrap{max-width:1200px;margin:0 auto}
header{display:flex;flex-wrap:wrap;justify-content:space-between;align-items:center;gap:12px;margin-bottom:16px;padding:14px 18px;background:var(--card);border:1px solid var(--border);border-radius:12px}
h1{font-size:1.2rem;font-weight:700;color:var(--accent)}
.badges{display:flex;flex-wrap:wrap;gap:8px;font-size:.82rem}
.badge{padding:4px 10px;border-radius:999px;background:#0f172a;border:1px solid var(--border)}
.badge.ok{border-color:var(--green);color:var(--green)}
.badge.err{border-color:var(--red);color:var(--red)}
.grid{display:grid;grid-template-columns:1fr 1.15fr;gap:16px}
@media(max-width:860px){.grid{grid-template-columns:1fr}}
.card{background:var(--card);border:1px solid var(--border);border-radius:12px;padding:16px;margin-bottom:16px}
.card h2{font-size:1rem;margin-bottom:12px;color:#f8fafc;border-bottom:1px solid var(--border);padding-bottom:8px;display:flex;justify-content:space-between;align-items:center}
.form-grid{display:grid;grid-template-columns:1fr 1fr;gap:10px}
@media(max-width:520px){.form-grid{grid-template-columns:1fr}}
label{display:block;font-size:.78rem;color:var(--muted);margin-bottom:4px}
input,select,textarea{width:100%;padding:8px 10px;background:#0f172a;border:1px solid var(--border);border-radius:8px;color:var(--text);font-size:.88rem}
input:focus,select:focus,textarea:focus{outline:none;border-color:var(--accent)}
.checks{display:flex;flex-wrap:wrap;gap:14px;margin:12px 0}
.checks label{display:flex;align-items:center;gap:6px;color:var(--text);font-size:.85rem;cursor:pointer}
.checks input{width:auto}
.btn-row{display:flex;flex-wrap:wrap;gap:8px;margin-top:12px}
button{padding:8px 14px;border:none;border-radius:8px;font-size:.86rem;font-weight:600;cursor:pointer;background:var(--accent);color:#0f172a;transition:opacity .15s}
button:hover{opacity:.9}
button.sec{background:#334155;color:var(--text)}
button.green{background:var(--green);color:#052e16}
button.red{background:var(--red);color:#fff}
button.sm{padding:5px 10px;font-size:.78rem}
.presets{display:flex;flex-wrap:wrap;gap:6px;margin-bottom:12px}
.rx-log{height:360px;overflow-y:auto;background:#0b1120;border:1px solid var(--border);border-radius:8px;padding:8px;font-family:ui-monospace,Consolas,monospace;font-size:.8rem}
.rx-item{padding:6px 8px;border-bottom:1px solid #1e293b}
.rx-item:last-child{border-bottom:none}
.rx-meta{color:var(--muted);font-size:.74rem;display:flex;gap:10px;flex-wrap:wrap}
.rx-hex{color:#7dd3fc;word-break:break-all;margin-top:2px}
.rx-asc{color:#cbd5e1;word-break:break-all}
.toast{position:fixed;bottom:20px;right:20px;background:#0284c7;color:#fff;padding:10px 16px;border-radius:8px;font-size:.86rem;display:none;z-index:99}
</style>
</head>
<body>
<div class="wrap">
<header>
  <div>
    <h1>ESP32-C6 CC1101 + PA 无线收发控制台</h1>
    <div style="font-size:.78rem;color:var(--muted)" id="wifiInfo">Wi-Fi: loading...</div>
  </div>
  <div class="badges">
    <span class="badge" id="chipBadge">Chip: --</span>
    <span class="badge" id="stateBadge">State: --</span>
    <span class="badge" id="rssiBadge">RSSI: -- dBm</span>
    <span class="badge" id="cntBadge">RX: 0 | TX: 0 | Err: 0</span>
  </div>
</header>

<div class="grid">
  <div>
    <div class="card">
      <h2>RF 参数配置 (26MHz XOSC)</h2>
      <div class="presets">
        <button class="sec sm" onclick="applyPreset(433.92,1,38.4,20,101.56)">433.92M GFSK 38.4k</button>
        <button class="sec sm" onclick="applyPreset(433.92,0,4.8,25,101.56)">433.92M 2FSK 4.8k</button>
        <button class="sec sm" onclick="applyPreset(433.92,3,4.8,0,203.12)">433.92M OOK 4.8k</button>
        <button class="sec sm" onclick="applyPreset(315.00,3,4.8,0,203.12)">315M OOK 4.8k</button>
        <button class="sec sm" onclick="applyPreset(868.30,1,38.4,20,101.56)">868.3M GFSK 38.4k</button>
      </div>
      <div class="form-grid">
        <div><label>中心频率 (MHz)</label><input id="freq_mhz" type="number" step="0.001" value="433.920"></div>
        <div><label>调制方式</label>
          <select id="modulation">
            <option value="0">2-FSK</option>
            <option value="1" selected>GFSK</option>
            <option value="3">ASK / OOK</option>
            <option value="4">4-FSK</option>
            <option value="7">MSK</option>
          </select>
        </div>
        <div><label>波特率 Data Rate (kbps)</label><input id="datarate_kbps" type="number" step="0.1" value="38.4"></div>
        <div><label>频偏 Deviation (kHz)</label><input id="deviation_khz" type="number" step="0.5" value="20.0"></div>
        <div><label>接收带宽 RX BW (kHz)</label><input id="rx_bw_khz" type="number" step="1" value="101.56"></div>
        <div><label>发射功率 TX Power (dBm)</label>
          <select id="tx_power_dbm">
            <option value="-30">-30 dBm</option>
            <option value="-20">-20 dBm</option>
            <option value="-15">-15 dBm</option>
            <option value="-10">-10 dBm</option>
            <option value="0">0 dBm</option>
            <option value="5">+5 dBm</option>
            <option value="7">+7 dBm</option>
            <option value="10" selected>+10 dBm (PA)</option>
          </select>
        </div>
        <div><label>信道 Channel (0-255)</label><input id="channel" type="number" min="0" max="255" value="0"></div>
        <div><label>信道间隔 Spacing (kHz)</label><input id="ch_spacing_khz" type="number" step="1" value="199.95"></div>
        <div><label>同步字模式 Sync Mode</label>
          <select id="sync_mode">
            <option value="0">0: 无前导/同步</option>
            <option value="1">1: 15/16 bits</option>
            <option value="2">2: 16/16 bits</option>
            <option value="3">3: 30/32 bits</option>
            <option value="5">5: 15/16 + CS</option>
            <option value="6" selected>6: 16/16 + CS</option>
          </select>
        </div>
        <div><label>同步字 Sync Word (Hex)</label><input id="sync_word" type="text" value="D391" maxlength="4"></div>
        <div><label>包长模式</label>
          <select id="variable_len">
            <option value="1" selected>可变长度 (Variable)</option>
            <option value="0">固定长度 (Fixed)</option>
          </select>
        </div>
        <div><label>包长度 / 最大长度 (1-61)</label><input id="pkt_len" type="number" min="1" max="61" value="61"></div>
        <div><label>地址过滤</label>
          <select id="addr_chk">
            <option value="0" selected>关闭</option>
            <option value="1">匹配本机地址</option>
            <option value="2">匹配本机或0x00</option>
            <option value="3">匹配本机/0x00/0xFF</option>
          </select>
        </div>
        <div><label>本机地址 Addr (Hex)</label><input id="dev_addr" type="text" value="00" maxlength="2"></div>
      </div>
      <div class="checks">
        <label><input type="checkbox" id="crc_en" checked> CRC 校验</label>
        <label><input type="checkbox" id="drop_crc_err" checked> 过滤 CRC 错误包</label>
        <label><input type="checkbox" id="white_data" checked> 数据白化 (Whitening)</label>
        <label><input type="checkbox" id="continuous_rx" checked> 持续接收 (Continuous RX)</label>
      </div>
      <div class="btn-row">
        <button onclick="saveConfig(false)">应用参数 (Apply)</button>
        <button class="green" onclick="saveConfig(true)">应用并保存到 Flash</button>
      </div>
    </div>

    <div class="card">
      <h2>Wi-Fi 连接设置 (STA)</h2>
      <div class="form-grid">
        <div><label>Wi-Fi SSID</label><input id="sta_ssid" type="text" placeholder="路由器名称"></div>
        <div><label>Wi-Fi 密码</label><input id="sta_pass" type="password" placeholder="密码"></div>
      </div>
      <div class="btn-row">
        <button class="sec" onclick="saveWifi()">保存并连接 Wi-Fi</button>
      </div>
    </div>
  </div>

  <div>
    <div class="card">
      <h2>数据发射 (TX)
        <button id="rxToggleBtn" class="sm green" onclick="toggleRx()">RX 运行中</button>
      </h2>
      <div style="margin-bottom:10px">
        <label>发送内容 (支持文本或 Hex 字节，最大 61 字节)</label>
        <textarea id="txPayload" rows="3" placeholder="例如: Hello CC1101! 或 AA BB CC 01 02"></textarea>
      </div>
      <div class="form-grid">
        <div><label>格式 Format</label>
          <select id="txFormat">
            <option value="text" selected>ASCII / UTF-8 文本</option>
            <option value="hex">HEX 十六进制 (空格分隔)</option>
          </select>
        </div>
        <div style="display:grid;grid-template-columns:1fr 1fr;gap:8px">
          <div><label>重复次数</label><input id="txRepeat" type="number" min="1" max="20" value="1"></div>
          <div><label>间隔 (ms)</label><input id="txInterval" type="number" min="20" max="5000" value="200"></div>
        </div>
      </div>
      <div class="btn-row">
        <button onclick="sendTx()">发送数据包 (Transmit)</button>
      </div>
    </div>

    <div class="card">
      <h2>实时接收日志 (RX FIFO)
        <button class="sec sm" onclick="clearRx()">清空日志</button>
      </h2>
      <div class="rx-log" id="rxLog"></div>
    </div>
  </div>
</div>
</div>
<div class="toast" id="toast"></div>
<script>
let lastSeq = 0;
let rxActive = true;

function toast(msg){
  const t = document.getElementById('toast');
  t.textContent = msg;
  t.style.display = 'block';
  setTimeout(()=>t.style.display='none', 2500);
}

function applyPreset(f, m, dr, dev, bw){
  document.getElementById('freq_mhz').value = f;
  document.getElementById('modulation').value = m;
  document.getElementById('datarate_kbps').value = dr;
  document.getElementById('deviation_khz').value = dev;
  document.getElementById('rx_bw_khz').value = bw;
  toast('已填入预设，点击"应用参数"生效');
}

async function loadConfig(){
  const r = await fetch('/api/config');
  const c = await r.json();
  document.getElementById('freq_mhz').value = c.freq_mhz.toFixed(3);
  document.getElementById('modulation').value = c.modulation;
  document.getElementById('datarate_kbps').value = c.datarate_kbps;
  document.getElementById('deviation_khz').value = c.deviation_khz;
  document.getElementById('rx_bw_khz').value = c.rx_bw_khz;
  document.getElementById('channel').value = c.channel;
  document.getElementById('ch_spacing_khz').value = c.ch_spacing_khz;
  document.getElementById('sync_mode').value = c.sync_mode;
  document.getElementById('sync_word').value = c.sync_word.toString(16).toUpperCase().padStart(4,'0');
  document.getElementById('variable_len').value = c.variable_len ? '1' : '0';
  document.getElementById('pkt_len').value = c.pkt_len;
  document.getElementById('crc_en').checked = c.crc_en;
  document.getElementById('drop_crc_err').checked = c.drop_crc_err;
  document.getElementById('white_data').checked = c.white_data;
  document.getElementById('addr_chk').value = c.addr_chk;
  document.getElementById('dev_addr').value = c.dev_addr.toString(16).toUpperCase().padStart(2,'0');
  document.getElementById('tx_power_dbm').value = c.tx_power_dbm;
  document.getElementById('continuous_rx').checked = c.continuous_rx;
}

async function saveConfig(persist){
  const body = {
    freq_mhz: parseFloat(document.getElementById('freq_mhz').value),
    modulation: parseInt(document.getElementById('modulation').value),
    datarate_kbps: parseFloat(document.getElementById('datarate_kbps').value),
    deviation_khz: parseFloat(document.getElementById('deviation_khz').value),
    rx_bw_khz: parseFloat(document.getElementById('rx_bw_khz').value),
    channel: parseInt(document.getElementById('channel').value),
    ch_spacing_khz: parseFloat(document.getElementById('ch_spacing_khz').value),
    sync_mode: parseInt(document.getElementById('sync_mode').value),
    sync_word: parseInt(document.getElementById('sync_word').value, 16) || 0xD391,
    variable_len: document.getElementById('variable_len').value === '1',
    pkt_len: parseInt(document.getElementById('pkt_len').value),
    crc_en: document.getElementById('crc_en').checked,
    drop_crc_err: document.getElementById('drop_crc_err').checked,
    white_data: document.getElementById('white_data').checked,
    addr_chk: parseInt(document.getElementById('addr_chk').value),
    dev_addr: parseInt(document.getElementById('dev_addr').value, 16) || 0,
    tx_power_dbm: parseInt(document.getElementById('tx_power_dbm').value),
    continuous_rx: document.getElementById('continuous_rx').checked,
    save_nvs: persist
  };
  const r = await fetch('/api/config', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify(body)});
  const res = await r.json();
  toast(res.ok ? (persist ? '参数已应用并保存至 Flash' : '参数已应用') : ('配置失败: '+res.error));
}

async function toggleRx(){
  const next = !rxActive;
  await fetch('/api/rx/mode', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({enable:next})});
  rxActive = next;
  updateRxBtn();
}

function updateRxBtn(){
  const b = document.getElementById('rxToggleBtn');
  b.textContent = rxActive ? 'RX 运行中 (点击暂停)' : 'RX 已暂停 (点击开启)';
  b.className = rxActive ? 'sm green' : 'sm red';
}

async function sendTx(){
  const payload = document.getElementById('txPayload').value;
  if(!payload.trim()){ toast('请输入发送内容'); return; }
  const body = {
    format: document.getElementById('txFormat').value,
    payload: payload,
    repeat: parseInt(document.getElementById('txRepeat').value) || 1,
    interval_ms: parseInt(document.getElementById('txInterval').value) || 200
  };
  const r = await fetch('/api/tx', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify(body)});
  const res = await r.json();
  toast(res.ok ? ('已发送 '+res.sent+' 次 ('+res.bytes+' 字节)') : ('发送失败: '+res.error));
}

async function clearRx(){
  await fetch('/api/rx/clear', {method:'POST'});
  document.getElementById('rxLog').innerHTML = '';
}

async function saveWifi(){
  const ssid = document.getElementById('sta_ssid').value;
  const pass = document.getElementById('sta_pass').value;
  const r = await fetch('/api/wifi', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({ssid, password:pass})});
  const res = await r.json();
  toast(res.ok ? 'Wi-Fi 配置已保存，正在尝试连接...' : 'Wi-Fi 配置失败');
}

const MARC_NAMES = {1:'IDLE', 13:'RX', 17:'RX_OVF', 19:'TX', 22:'TX_UNF'};

async function pollStatus(){
  try{
    const r = await fetch('/api/status');
    const s = await r.json();
    const cb = document.getElementById('chipBadge');
    cb.textContent = s.detected ? `CC1101 (v0x${s.version.toString(16).padStart(2,'0')})` : 'CC1101 未检测到';
    cb.className = 'badge ' + (s.detected ? 'ok' : 'err');
    document.getElementById('stateBadge').textContent = 'State: ' + (MARC_NAMES[s.marcstate] || s.marcstate);
    document.getElementById('rssiBadge').textContent = `RSSI: ${s.rssi_dbm} dBm`;
    document.getElementById('cntBadge').textContent = `RX: ${s.rx_count} | TX: ${s.tx_count} | Err: ${s.rx_crc_err_count}`;
    rxActive = s.rx_active;
    updateRxBtn();
    let wtxt = `AP: ${s.wifi.ap_ssid} (${s.wifi.ap_ip})`;
    if(s.wifi.sta_connected) wtxt += ` | STA: ${s.wifi.sta_ssid} (${s.wifi.sta_ip})`;
    else if(s.wifi.sta_configured) wtxt += ` | STA: ${s.wifi.sta_ssid} (连接中...)`;
    document.getElementById('wifiInfo').textContent = wtxt;
  }catch(e){}
}

async function pollRx(){
  try{
    const r = await fetch('/api/rx?since=' + lastSeq);
    const d = await r.json();
    if(d.packets && d.packets.length){
      const log = document.getElementById('rxLog');
      for(const p of d.packets){
        lastSeq = Math.max(lastSeq, p.seq);
        const div = document.createElement('div');
        div.className = 'rx-item';
        const crcTag = p.crc_ok ? '<span style="color:#22c55e">CRC OK</span>' : '<span style="color:#ef4444">CRC ERR</span>';
        div.innerHTML = `<div class="rx-meta"><span>#${p.seq}</span><span>${p.len}B</span><span>RSSI ${p.rssi_dbm} dBm</span><span>LQI ${p.lqi}</span>${crcTag}</div>` +
                        `<div class="rx-hex">${p.hex}</div>` +
                        `<div class="rx-asc">${p.ascii.replace(/</g,'&lt;')}</div>`;
        log.prepend(div);
      }
      while(log.children.length > 100) log.removeChild(log.lastChild);
    }
  }catch(e){}
}

loadConfig();
pollStatus();
setInterval(pollStatus, 1200);
setInterval(pollRx, 400);
</script>
</body>
</html>
)rawliteral";
