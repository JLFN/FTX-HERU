// HTML served by the built-in web server.
//
// {{TOKENS}} are replaced in main.cpp. Password values are never placed in
// these pages: only a "stored" or "not set" label is shown.

#pragma once

static const char kIndexHtml[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{{FRIENDLY}} - HERU FTX</title>
<style>
:root{color-scheme:light;--bg:#eef2f5;--card:#fff;--ink:#1b2530;--muted:#61707f;
--line:#d8e0e7;--accent:#0b6e69;--accent-ink:#fff;--danger:#a5312a;--ok:#1f7a45}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.5 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
header{background:var(--card);border-bottom:1px solid var(--line);padding:18px 20px}
header .wrap,main,footer .wrap{max-width:980px;margin:0 auto}
h1{font-size:1.35rem;margin:0}
.sub{margin:2px 0 10px;color:var(--muted);font-size:.9rem}
nav a{color:var(--accent);text-decoration:none;font-weight:600;margin-right:16px}
nav a.active{color:var(--ink);text-decoration:underline}
main{padding:20px;display:grid;gap:16px}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(170px,1fr));gap:16px}
.card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:16px 18px;box-shadow:0 1px 2px rgba(16,32,48,.05)}
.card h2{font-size:.8rem;text-transform:uppercase;letter-spacing:.06em;color:var(--muted);margin:0 0 8px}
.value{font-size:2rem;font-weight:650;margin:0;font-variant-numeric:tabular-nums}
.unit{font-size:1rem;color:var(--muted);margin-left:2px}
.pill{display:inline-block;margin-left:8px;padding:2px 10px;border-radius:999px;background:#e5eaee;font-size:.85rem;font-weight:600}
.pill.on{background:#d8f0e1;color:var(--ok)}
.row{display:flex;align-items:center;justify-content:space-between;gap:12px;padding:10px 0;border-top:1px solid var(--line)}
.row:first-of-type{border-top:0}
.buttons{display:flex;gap:8px}
button{font:inherit;padding:8px 16px;border-radius:8px;border:1px solid var(--line);background:#f7f9fb;color:var(--ink);cursor:pointer}
button:hover{background:#edf2f5}
button.primary{background:var(--accent);border-color:var(--accent);color:var(--accent-ink);font-weight:600}
button.danger{background:#fff;border-color:var(--danger);color:var(--danger)}
.facts{display:grid;grid-template-columns:auto 1fr;gap:6px 18px;margin:0}
.facts dt{color:var(--muted)}
.facts dd{margin:0;font-variant-numeric:tabular-nums}
.muted{color:var(--muted);font-size:.9rem}
.banner{max-width:980px;margin:16px auto 0;padding:12px 16px;border-radius:10px;background:#fff6d8;border:1px solid #e8d48a;color:#5c4700}
.banner a{color:#5c4700}
footer{color:var(--muted);font-size:.85rem;padding:8px 20px 28px;text-align:center}
@media(max-width:520px){.value{font-size:1.6rem}}
</style>
</head>
<body>
<header><div class="wrap">
<h1>{{FRIENDLY}}</h1>
<p class="sub">HERU FTX radio bridge · firmware {{VERSION}}</p>
<nav><a class="active" href="/">Status</a><a href="/settings">Settings</a></nav>
</div></header>
{{AP_BANNER}}
<main>
<section class="grid">
<article class="card"><h2>Outdoor air</h2><p class="value"><span id="outdoor">--</span><span class="unit">°C</span></p></article>
<article class="card"><h2>Extract air</h2><p class="value"><span id="extract">--</span><span class="unit">°C</span></p></article>
<article class="card"><h2>Supply air</h2><p class="value"><span id="supply">--</span><span class="unit">°C</span></p></article>
<article class="card"><h2>Exhaust air</h2><p class="value"><span id="exhaust">--</span><span class="unit">°C</span></p></article>
<article class="card"><h2>Supply fan</h2><p class="value"><span id="fan-supply">--</span><span class="unit">rpm</span></p></article>
<article class="card"><h2>Extract fan</h2><p class="value"><span id="fan-extract">--</span><span class="unit">rpm</span></p></article>
</section>
<section class="card">
<h2>Control</h2>
<div class="row"><div><strong>Away mode</strong><span id="away" class="pill">--</span></div>
<div class="buttons"><button onclick="setMode('away',1)">On</button><button onclick="setMode('away',0)">Off</button></div></div>
<div class="row"><div><strong>Boost</strong><span id="boost" class="pill">--</span></div>
<div class="buttons"><button onclick="setMode('boost',1)">On</button><button onclick="setMode('boost',0)">Off</button></div></div>
<p id="message" class="muted" role="status"></p>
</section>
<section class="card">
<h2>System</h2>
<dl class="facts">
<dt>Network</dt><dd id="network">--</dd>
<dt>Signal</dt><dd id="rssi">--</dd>
<dt>Uptime</dt><dd id="uptime">--</dd>
<dt>Radio frames</dt><dd id="frames">--</dd>
<dt>Radio timeouts</dt><dd id="timeouts">--</dd>
<dt>Last frame</dt><dd id="age">--</dd>
</dl>
</section>
</main>
<footer><div class="wrap">{{FRIENDLY}} · <a href="/api/status">status JSON</a></div></footer>
<script>
const csrf = "{{CSRF}}";
function setText(id, text) { document.getElementById(id).textContent = text; }
function setPill(id, on, label) {
  const el = document.getElementById(id);
  el.textContent = label;
  el.className = 'pill' + (on ? ' on' : '');
}
function duration(seconds) {
  if (seconds < 60) return seconds + ' s';
  const m = Math.floor(seconds / 60);
  if (m < 60) return m + ' min';
  const h = Math.floor(m / 60);
  return h + ' h ' + (m % 60) + ' min';
}
async function refresh() {
  try {
    const r = await fetch('/api/status', {cache: 'no-store'});
    if (!r.ok) throw new Error(r.status);
    const s = await r.json();
    const t = s.temperatures || {};
    setText('outdoor', t.valid ? t.outdoor.toFixed(1) : '--');
    setText('extract', t.valid ? t.extract.toFixed(1) : '--');
    setText('supply', t.valid ? t.supply.toFixed(1) : '--');
    setText('exhaust', t.valid ? t.exhaust.toFixed(1) : '--');
    const f = s.fans || {};
    setText('fan-supply', f.valid ? f.supply : '--');
    setText('fan-extract', f.valid ? f.extract : '--');
    setPill('away', s.away, s.away ? 'On' : 'Off');
    setPill('boost', s.boost, s.boost ? 'On' : 'Off');
    const w = s.wifi || {};
    setText('network', w.ap ? ('Setup AP ' + w.ip) : (w.connected ? (w.ip + ' · ' + w.ssid) : 'disconnected'));
    setText('rssi', w.connected && !w.ap ? (w.rssi + ' dBm') : '--');
    setText('uptime', duration(s.uptime));
    setText('frames', s.radio.validFrames + ' valid · ' + s.radio.badFrames + ' bad');
    setText('timeouts', String(s.radio.timeouts));
    setText('age', s.radio.lastFrameAge < 0 ? 'no frame yet' : (s.radio.lastFrameAge + ' s ago'));
  } catch (e) {
    document.getElementById('message').textContent = 'Connection lost. Retrying.';
  }
}
async function setMode(kind, on) {
  document.getElementById('message').textContent = 'Sending command.';
  try {
    const r = await fetch('/api/' + kind + '?on=' + (on ? 1 : 0), {
      method: 'POST', headers: {'X-CSRF-Token': csrf}
    });
    const data = await r.json().catch(() => ({}));
    document.getElementById('message').textContent = data.ok ? 'Command queued.' : 'Command rejected.';
  } catch (e) {
    document.getElementById('message').textContent = 'Command failed.';
  }
  refresh();
}
refresh();
setInterval(refresh, 2000);
</script>
</body>
</html>)HTML";

static const char kSettingsHtml[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Settings - {{FRIENDLY}}</title>
<style>
:root{color-scheme:light;--bg:#eef2f5;--card:#fff;--ink:#1b2530;--muted:#61707f;
--line:#d8e0e7;--accent:#0b6e69;--accent-ink:#fff;--danger:#a5312a;--ok:#1f7a45}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.5 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
header{background:var(--card);border-bottom:1px solid var(--line);padding:18px 20px}
header .wrap,main,footer .wrap{max-width:860px;margin:0 auto}
h1{font-size:1.35rem;margin:0}
.sub{margin:2px 0 10px;color:var(--muted);font-size:.9rem}
nav a{color:var(--accent);text-decoration:none;font-weight:600;margin-right:16px}
nav a.active{color:var(--ink);text-decoration:underline}
main{padding:20px;display:grid;gap:16px}
.card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:18px 20px}
.card h2{font-size:1.05rem;margin:0 0 4px}
.card p.hint{color:var(--muted);font-size:.9rem;margin:0 0 14px}
label{display:grid;gap:5px;margin:12px 0;font-weight:550}
label.check{display:flex;align-items:center;gap:9px;font-weight:500;margin:10px 0}
label.check input{width:18px;height:18px}
input[type=text],input[type=password],input[type=number]{font:inherit;padding:9px 11px;border:1px solid var(--line);border-radius:8px;background:#fbfcfd;color:var(--ink);width:100%}
input:focus{outline:2px solid #9fd0cc;border-color:var(--accent)}
.state{font-weight:500;color:var(--muted);font-size:.85rem}
.state.set{color:var(--ok)}
.two{display:grid;grid-template-columns:1fr 1fr;gap:0 16px}
@media(max-width:620px){.two{grid-template-columns:1fr}}
button{font:inherit;padding:10px 18px;border-radius:8px;border:1px solid var(--line);background:#f7f9fb;color:var(--ink);cursor:pointer}
button:hover{background:#edf2f5}
button.primary{background:var(--accent);border-color:var(--accent);color:var(--accent-ink);font-weight:600}
button.danger{background:#fff;border-color:var(--danger);color:var(--danger)}
.actions{display:flex;gap:12px;align-items:center;flex-wrap:wrap}
.banner{max-width:860px;margin:16px auto 0;padding:12px 16px;border-radius:10px;background:#fff6d8;border:1px solid #e8d48a;color:#5c4700}
.banner a{color:#5c4700}
.error{max-width:860px;margin:16px auto 0;padding:12px 16px;border-radius:10px;background:#fbe4e2;border:1px solid #e0a49f;color:#6b1a16}
.success{max-width:860px;margin:16px auto 0;padding:12px 16px;border-radius:10px;background:#dff2e6;border:1px solid #9fd0b2;color:#144d2c}
footer{color:var(--muted);font-size:.85rem;padding:8px 20px 28px;text-align:center}
</style>
</head>
<body>
<header><div class="wrap">
<h1>Settings</h1>
<p class="sub">{{FRIENDLY}} · firmware {{VERSION}}</p>
<nav><a href="/">Status</a><a class="active" href="/settings">Settings</a></nav>
</div></header>
{{AP_BANNER}}
{{ERROR}}
<main>
<form method="post" action="/settings">
<input type="hidden" name="csrf" value="{{CSRF}}">

<section class="card">
<h2>WiFi</h2>
<p class="hint">Leave a password field blank to keep the stored value. Changing WiFi settings restarts the device.</p>
<label>Network name (SSID)
<input name="wifi_ssid" value="{{WIFI_SSID}}" maxlength="32" autocomplete="off">
</label>
<label>WiFi password <span class="state {{WIFI_PASS_CLASS}}">{{WIFI_PASS_STATE}}</span>
<input type="password" name="wifi_password" maxlength="63" autocomplete="new-password" placeholder="leave blank to keep">
</label>
<label class="check"><input type="checkbox" name="clear_wifi_password"> Clear the stored WiFi password (open network)</label>
<label>Setup access point password <span class="state {{AP_PASS_CLASS}}">{{AP_PASS_STATE}}</span>
<input type="password" name="ap_password" maxlength="63" autocomplete="new-password" placeholder="leave blank to keep">
</label>
<label class="check"><input type="checkbox" name="clear_ap_password"> Use an open setup access point (no password)</label>
<label class="check"><input type="checkbox" name="static_ip" {{STATIC_IP_CHECKED}}> Use a fixed IP address</label>
<div class="two">
<label>IP address<input name="ip" value="{{IP}}" placeholder="192.168.1.226"></label>
<label>Gateway<input name="gateway" value="{{GATEWAY}}" placeholder="192.168.1.1"></label>
<label>Subnet mask<input name="subnet" value="{{SUBNET}}" placeholder="255.255.255.0"></label>
<label>DNS server<input name="dns" value="{{DNS}}" placeholder="192.168.1.1"></label>
</div>
</section>

<section class="card">
<h2>Identity</h2>
<p class="hint">The node id becomes the MQTT topic segment and the Home Assistant unique id prefix.</p>
<div class="two">
<label>Node id<input name="node_id" value="{{NODE_ID}}" maxlength="24" pattern="[a-z0-9_]+"></label>
<label>Display name<input name="friendly_name" value="{{FRIENDLY_NAME}}" maxlength="48"></label>
</div>
</section>

<section class="card">
<h2>MQTT and Home Assistant</h2>
<p class="hint">With discovery enabled, Home Assistant creates the entities automatically.</p>
<label class="check"><input type="checkbox" name="mqtt_enabled" {{MQTT_ENABLED_CHECKED}}> Enable MQTT</label>
<div class="two">
<label>Broker host<input name="mqtt_host" value="{{MQTT_HOST}}" placeholder="192.168.1.10"></label>
<label>Broker port<input type="number" name="mqtt_port" value="{{MQTT_PORT}}" min="1" max="65535"></label>
<label>Username<input name="mqtt_user" value="{{MQTT_USER}}" autocomplete="off"></label>
<label>Password <span class="state {{MQTT_PASS_CLASS}}">{{MQTT_PASS_STATE}}</span>
<input type="password" name="mqtt_password" autocomplete="new-password" placeholder="leave blank to keep">
</label>
</div>
<label class="check"><input type="checkbox" name="clear_mqtt_password"> Clear the stored MQTT password</label>
<div class="two">
<label>Base topic<input name="mqtt_base_topic" value="{{MQTT_BASE}}" maxlength="32"></label>
<label>Discovery prefix<input name="mqtt_discovery_prefix" value="{{MQTT_DISCOVERY_PREFIX}}" maxlength="32"></label>
</div>
<label class="check"><input type="checkbox" name="mqtt_discovery" {{MQTT_DISCOVERY_CHECKED}}> Publish Home Assistant discovery</label>
</section>

<section class="card">
<h2>Modbus TCP</h2>
<p class="hint">The register map is documented in docs/modbus.md. Port 80 is reserved for this web page.</p>
<div class="two">
<label>Port<input type="number" name="modbus_port" value="{{MODBUS_PORT}}" min="1" max="65535"></label>
<label>Unit id<input type="number" name="modbus_unit" value="{{MODBUS_UNIT}}" min="1" max="247"></label>
</div>
</section>

<section class="card">
<h2>Radio timing</h2>
<div class="two">
<label>Poll interval (ms)<input type="number" name="poll_interval_ms" value="{{POLL_MS}}" min="250" max="60000"></label>
<label>Response timeout (ms)<input type="number" name="response_timeout_ms" value="{{RESPONSE_TIMEOUT_MS}}" min="20" max="2000"></label>
</div>
</section>

<section class="card">
<h2>Security</h2>
<p class="hint">The admin password protects this page and the control API. Leave it empty to allow access without a password on your LAN. OTA is enabled only when an OTA password is set.</p>
<div class="two">
<label>Admin password <span class="state {{ADMIN_PASS_CLASS}}">{{ADMIN_PASS_STATE}}</span>
<input type="password" name="admin_password" autocomplete="new-password" placeholder="leave blank to keep">
</label>
<label>OTA password <span class="state {{OTA_PASS_CLASS}}">{{OTA_PASS_STATE}}</span>
<input type="password" name="ota_password" autocomplete="new-password" placeholder="leave blank to keep">
</label>
</div>
<label class="check"><input type="checkbox" name="clear_admin_password"> Remove the admin password</label>
<label class="check"><input type="checkbox" name="clear_ota_password"> Disable OTA</label>
</section>

<div class="actions">
<button class="primary" type="submit">Save settings</button>
<span class="muted">The device restarts after saving.</span>
</div>
</form>

<section class="card">
<h2>System</h2>
<p class="hint">A restart keeps all settings. A factory reset erases WiFi, MQTT and security settings and returns to the setup access point. You can also hold the BOOT button for five seconds.</p>
<div class="actions">
<form method="post" action="/api/restart"><input type="hidden" name="csrf" value="{{CSRF}}"><button type="submit">Restart</button></form>
<form method="post" action="/api/factory-reset" onsubmit="return confirm('Erase all settings and start the setup access point?')"><input type="hidden" name="csrf" value="{{CSRF}}"><button class="danger" type="submit">Factory reset</button></form>
</div>
</section>
</main>
<footer><div class="wrap">{{FRIENDLY}} · <a href="/api/settings">settings JSON</a></div></footer>
</body>
</html>)HTML";

static const char kMessageHtml[] = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{{TITLE}}</title>
<style>body{margin:0;background:#eef2f5;color:#1b2530;font:16px/1.6 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
main{max-width:640px;margin:12vh auto;padding:28px;background:#fff;border:1px solid #d8e0e7;border-radius:14px}
h1{font-size:1.25rem;margin:0 0 8px}p{color:#475563}a{color:#0b6e69}</style>
</head><body><main>
<h1>{{TITLE}}</h1>
<p>{{BODY}}</p>
<p><a href="/">Back to status</a></p>
</main></body></html>)HTML";
