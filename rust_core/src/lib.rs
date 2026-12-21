use axum::{
    Json, Router, body::Body, extract::{Query, State},
    http::{StatusCode, header}, response::{Html, IntoResponse, Response},
    routing::{get, post},
};
use base64::{Engine as _, engine::general_purpose::STANDARD as B64};
use bytes::Bytes;
use chrono::Local;
use qrcode::{Color, QrCode};
use serde::{Deserialize, Serialize};
use serde_json::{Value, json};
use std::{
    collections::{HashMap, HashSet}, convert::Infallible,
    ffi::{CStr, CString, c_char, c_int}, fs, net::UdpSocket, path::PathBuf,
    sync::{Arc, Mutex, OnceLock, atomic::{AtomicBool, Ordering}}, time::Duration,
};
use tokio::sync::mpsc;
use tokio_stream::wrappers::ReceiverStream;
use uuid::Uuid;

#[repr(C)]
pub struct VdBuffer { pub data: *mut u8, pub len: usize, pub orig_w: c_int, pub orig_h: c_int }
type VdCaptureFn = extern "C" fn(c_int, c_int, *mut VdBuffer) -> c_int;
type VdFreeBufFn = extern "C" fn(*mut u8, usize);
type VdExecActionFn = extern "C" fn(*const c_char, c_int, c_int, *mut c_char, usize);
#[repr(C)] #[derive(Clone, Copy)]
pub struct VdNativeCallbacks { pub capture_jpeg: VdCaptureFn, pub free_buf: VdFreeBufFn, pub exec_action: VdExecActionFn }

const SYSTEM_PROMPT: &str = r#"You are VelvetDive, a fast Windows desktop AI agent. Receive a screenshot and goal. Return ONLY valid JSON: {"thought":"short status","action":"click|double_click|right_click|move|type|hotkey|press|scroll|wait|open_app|done|ask_user","x":0-1000,"y":0-1000,"text":"...","keys":["ctrl","c"],"amount":-360,"seconds":1}. Coordinates are normalized 0..1000. Use ask_user before payments/passwords/deletions."#;

const MOBILE_HTML: &str = r#"<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>VelvetDive Mobile</title>
<style>:root{--bg:#120D0C;--sf:#221817;--sf2:#2C1F1D;--ac:#7A2538;--ac2:#A67C64;--tx:#F3EAE2;--mu:#B39D91;--bd:#3A2A27}*{box-sizing:border-box;margin:0;padding:0}
body{background:var(--bg);color:var(--tx);font-family:-apple-system,"Segoe UI",sans-serif;padding:16px}.w{max-width:500px;margin:0 auto;display:flex;flex-direction:column;gap:14px}
.c{background:var(--sf);border:1px solid var(--bd);border-radius:20px;padding:18px}h2{font-size:19px}p{color:var(--mu);font-size:12.5px}
input,textarea{width:100%;background:var(--sf2);color:var(--tx);border:1px solid var(--bd);border-radius:12px;padding:11px;font:inherit;margin-top:8px;outline:none}
.btn{width:100%;background:var(--ac);color:var(--tx);border:0;border-radius:12px;padding:12px;font-weight:600;margin-top:10px;cursor:pointer}.stop{background:#40191E;border:1px solid #6E2B33}
.row{display:flex;gap:8px;align-items:center;margin-top:8px}.n{width:24px;height:24px;border-radius:50%;background:var(--ac);display:grid;place-items:center;font-size:12px;font-weight:700;flex-shrink:0}
.scr{border:1px solid var(--bd);border-radius:14px;overflow:hidden;background:#0C0908;min-height:170px;display:grid;place-items:center}.scr img{width:100%;display:block}
.log{font-size:12px;color:var(--mu);padding:6px 0;border-bottom:1px solid var(--bd)}</style></head><body><div class="w">
<div class="c" id="login"><h2>VelvetDive Mobile</h2><p>Enter the 6-digit PIN shown on your PC.</p><input id="dev" value="My Phone"><input id="pin" inputmode="numeric" maxlength="6" placeholder="000000" style="text-align:center;font-size:20px;letter-spacing:6px"><button class="btn" onclick="auth()">Connect</button><p id="lmsg" style="margin-top:8px"></p></div>
<div id="app" style="display:none;flex-direction:column;gap:14px">
<div class="c" style="display:flex;justify-content:space-between;align-items:center"><div><h2>VelvetDive</h2><p id="st">Connected</p></div><button class="btn stop" style="width:auto;padding:9px 16px;margin:0" onclick="post('/api/stop')">Stop</button></div>
<div class="c"><h3>Live Screen</h3><div class="scr"><p id="smsg">Awaiting PC permission...</p><img id="img" style="display:none"></div><button class="btn" id="sbtn" onclick="post('/api/request-screen')">Request Screen Permission</button></div>
<div class="c"><h3>Steps (1 · 2 · 3)</h3><div class="row"><span class="n">1</span><input id="s1" placeholder="Step 1..." style="margin:0"></div><div class="row"><span class="n">2</span><input id="s2" placeholder="Step 2..." style="margin:0"></div><div class="row"><span class="n">3</span><input id="s3" placeholder="Step 3..." style="margin:0"></div><textarea id="free" rows="2" placeholder="Or free command..."></textarea><button class="btn" onclick="sendTask()">Run on PC</button><p id="cmsg"></p></div>
<div class="c"><h3>Activity</h3><div id="logs"></div></div></div></div><script>
let TK=localStorage.getItem('vd_tk')||'',ON=false,TOUCH=false;
async function post(p,b){return fetch(p+'?token='+encodeURIComponent(TK),{method:'POST',headers:{'Content-Type':'application/json'},body:b?JSON.stringify(b):'{}'});}
async function auth(){let r=await fetch('/api/auth',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({pin:pin.value,device:dev.value})});if(!r.ok){lmsg.textContent='Invalid PIN.';return;}TK=(await r.json()).token;localStorage.setItem('vd_tk',TK);enter();}
function enter(){login.style.display='none';app.style.display='flex';poll();setInterval(poll,1500);}
async function sendTask(){let st=[s1.value,s2.value,s3.value].map(x=>x.trim()).filter(Boolean),p=free.value.trim();if(st.length)p=(p?p+'\n':'')+st.map((x,i)=>(i+1)+'. '+x).join('\n');if(!p)return;let d=await(await post('/api/task',{prompt:p})).json();cmsg.textContent=d.pending?'Waiting PC approval...':'Started!';s1.value=s2.value=s3.value=free.value='';}
img.onclick=e=>{if(!TOUCH)return;let rc=img.getBoundingClientRect();post('/api/click',{x_norm:(e.clientX-rc.left)/rc.width,y_norm:(e.clientY-rc.top)/rc.height});};
async function poll(){let r=await fetch('/api/status?token='+encodeURIComponent(TK));if(r.status===401){localStorage.removeItem('vd_tk');location.reload();return;}let d=await r.json();TOUCH=d.touch;st.textContent=d.running?'Running: '+d.task:'Connected';
if(d.screen_allowed){if(!ON){ON=true;img.src='/api/stream?token='+encodeURIComponent(TK)+'&t='+Date.now();img.style.display='block';smsg.style.display='none';sbtn.style.display='none';}}else{ON=false;img.style.display='none';smsg.style.display='block';sbtn.style.display='block';}
logs.innerHTML=(d.logs||[]).slice(-8).reverse().map(x=>`<div class="log">${x}</div>`).join('');}if(TK)enter();</script></body></html>"#;

#[derive(Clone, Serialize)] struct LogItem { time: String, kind: String, source: String, message: String }
#[derive(Clone, Serialize)] struct SessionInfo { token: String, device: String, connected_at: String }
#[derive(Clone, Serialize)] struct PermReq { id: String, kind: String, token: String, device: String, detail: String }
struct Inner {
    config: Value, current_task: String, logs: Vec<LogItem>,
    sessions: HashMap<String, SessionInfo>, approved_screens: HashSet<String>, pending_perms: Vec<PermReq>,
}
#[derive(Clone)]
struct Core {
    cb: VdNativeCallbacks, rt: Arc<tokio::runtime::Runtime>, http: reqwest::Client,
    inner: Arc<Mutex<Inner>>, running: Arc<AtomicBool>, stop: Arc<AtomicBool>,
}
static CORE: OnceLock<Core> = OnceLock::new();

fn now_hms() -> String { Local::now().format("%H:%M:%S").to_string() }
fn gen_pin() -> String { format!("{}", 100_000 + (Uuid::new_v4().as_u128() % 900_000)) }
fn local_ip() -> String {
    UdpSocket::bind("0.0.0.0:0").and_then(|s| { s.connect("8.8.8.8:80")?; s.local_addr() })
        .map(|a| a.ip().to_string()).unwrap_or_else(|_| "127.0.0.1".into())
}
fn cfg_path() -> PathBuf {
    let dir = std::env::var("APPDATA").map(PathBuf::from).unwrap_or_else(|_| PathBuf::from(".")).join("VelvetDive");
    let _ = fs::create_dir_all(&dir);
    dir.join("config.json")
}
fn default_cfg() -> Value {
    json!({
        "api": { "provider": "gemini", "api_key": "", "base_url": "https://generativelanguage.googleapis.com/v1beta",
                 "model": "gemini-2.5-flash", "max_steps": 15, "action_delay": 0.8 },
        "security": { "pin": gen_pin(), "port": 8765, "public_url": "",
                      "require_screen_permission": true, "require_command_permission": false,
                      "allow_remote_touch": false, "stream_fps": 3, "stream_quality": 58 },
        "theme": {
            "bg": [0.071, 0.051, 0.047, 1.0], "sidebar": [0.098, 0.071, 0.067, 1.0],
            "surface": [0.133, 0.094, 0.090, 1.0], "surface2": [0.173, 0.122, 0.114, 1.0],
            "accent": [0.478, 0.145, 0.220, 1.0], "accent2": [0.651, 0.486, 0.392, 1.0],
            "text": [0.953, 0.918, 0.886, 1.0], "muted": [0.702, 0.616, 0.569, 1.0],
            "border": [0.227, 0.165, 0.153, 1.0], "font_path": "C:\\Windows\\Fonts\\segoeui.ttf", "font_size": 15.5
        }
    })
}
fn merge_json(dst: &mut Value, src: &Value) {
    match (dst, src) {
        (Value::Object(d), Value::Object(s)) => for (k, v) in s { merge_json(d.entry(k.clone()).or_insert(Value::Null), v); },
        (d, s) => *d = s.clone(),
    }
}
fn load_cfg() -> Value {
    let mut cfg = default_cfg();
    if let Ok(raw) = fs::read_to_string(cfg_path()) {
        if let Ok(v) = serde_json::from_str::<Value>(&raw) { merge_json(&mut cfg, &v); }
    } else {
        let _ = fs::write(cfg_path(), serde_json::to_string_pretty(&cfg).unwrap());
    }
    cfg
}
fn save_cfg(cfg: &Value) { if let Ok(t) = serde_json::to_string_pretty(cfg) { let _ = fs::write(cfg_path(), t); } }

impl Core {
    fn log(&self, kind: &str, msg: impl Into<String>, src: &str) {
        let mut st = self.inner.lock().unwrap();
        st.logs.push(LogItem { time: now_hms(), kind: kind.into(), source: src.into(), message: msg.into() });
        if st.logs.len() > 200 { let d = st.logs.len() - 200; st.logs.drain(0..d); }
    }
    fn capture(&self, max_w: i32, qual: i32) -> Option<(Vec<u8>, i32, i32)> {
        let mut buf = VdBuffer { data: std::ptr::null_mut(), len: 0, orig_w: 0, orig_h: 0 };
        if (self.cb.capture_jpeg)(max_w, qual, &mut buf) == 0 || buf.data.is_null() || buf.len == 0 { return None; }
        let bytes = unsafe { std::slice::from_raw_parts(buf.data, buf.len) }.to_vec();
        (self.cb.free_buf)(buf.data, buf.len);
        Some((bytes, buf.orig_w, buf.orig_h))
    }
    fn exec_action(&self, cmd: &Value, w: i32, h: i32) -> String {
        let Ok(cstr) = CString::new(cmd.to_string()) else { return "encode error".into(); };
        let mut out = vec![0u8; 512];
        (self.cb.exec_action)(cstr.as_ptr(), w, h, out.as_mut_ptr() as *mut c_char, out.len());
        unsafe { CStr::from_ptr(out.as_ptr() as *const c_char).to_string_lossy().into_owned() }
    }
    async fn call_ai(&self, api: &Value, prompt: &str, img: Option<&[u8]>) -> Result<String, String> {
        let provider = api["provider"].as_str().unwrap_or("gemini");
        let base = api["base_url"].as_str().unwrap_or("").trim_end_matches('/');
        let key = api["api_key"].as_str().unwrap_or("").trim();
        let model = api["model"].as_str().unwrap_or("").trim();
        if provider != "ollama" && key.is_empty() { return Err("API key is empty.".into()); }
        let b64 = img.map(|b| B64.encode(b));
        let resp = if provider == "gemini" {
            let mut parts = vec![json!({"text": prompt})];
            if let Some(ref b) = b64 { parts.push(json!({"inline_data": {"mime_type": "image/jpeg", "data": b}})); }
            self.http.post(format!("{base}/models/{model}:generateContent?key={key}")).json(&json!({
                "system_instruction": {"parts": [{"text": SYSTEM_PROMPT}]},
                "contents": [{"role": "user", "parts": parts}],
                "generationConfig": {"temperature": 0.1, "responseMimeType": "application/json"}
            })).send().await
        } else if provider == "anthropic" {
            let mut content = Vec::new();
            if let Some(ref b) = b64 { content.push(json!({"type": "image", "source": {"type": "base64", "media_type": "image/jpeg", "data": b}})); }
            content.push(json!({"type": "text", "text": prompt}));
            self.http.post(format!("{base}/messages")).header("x-api-key", key).header("anthropic-version", "2023-06-01")
                .json(&json!({"model": model, "max_tokens": 512, "system": SYSTEM_PROMPT, "messages": [{"role": "user", "content": content}]})).send().await
        } else {
            let uc: Value = if let Some(ref b) = b64 {
                json!([{"type":"text","text":prompt},{"type":"image_url","image_url":{"url":format!("data:image/jpeg;base64,{b}")}}])
            } else { json!(prompt) };
            let mut req = self.http.post(format!("{base}/chat/completions")).json(&json!({
                "model": model, "temperature": 0.1, "max_tokens": 450,
                "messages": [{"role":"system","content":SYSTEM_PROMPT},{"role":"user","content":uc}]
            }));
            if !key.is_empty() { req = req.bearer_auth(key); }
            req.send().await
        }.map_err(|e| format!("Network error: {e}"))?;
        let status = resp.status();
        let text = resp.text().await.unwrap_or_default();
        if !status.is_success() { return Err(format!("API error ({}): {}", status.as_u16(), &text[..text.len().min(180)])); }
        let v: Value = serde_json::from_str(&text).map_err(|e| e.to_string())?;
        let out = if provider == "gemini" { v["candidates"][0]["content"]["parts"][0]["text"].as_str() }
                  else if provider == "anthropic" { v["content"][0]["text"].as_str() }
                  else { v["choices"][0]["message"]["content"].as_str() };
        Ok(out.unwrap_or("").to_string())
    }
    fn spawn_task(&self, goal: String, source: String) {
        if self.running.swap(true, Ordering::SeqCst) { self.log("warn", "A task is already running.", &source); return; }
        self.stop.store(false, Ordering::SeqCst);
        let api = { let mut st = self.inner.lock().unwrap(); st.current_task = goal.clone(); st.config["api"].clone() };
        self.log("start", format!("Started: {goal}"), &source);
        let core = self.clone();
        self.rt.spawn(async move {
            let max_steps = api["max_steps"].as_u64().unwrap_or(15) as usize;
            let delay = api["action_delay"].as_f64().unwrap_or(0.8);
            let mut hist = String::new();
            for step in 1..=max_steps {
                if core.stop.load(Ordering::SeqCst) { core.log("warn", "Stopped.", &source); break; }
                let Some((jpg, w, h)) = core.capture(1280, 62) else { core.log("error", "Capture failed.", &source); break; };
                let prompt = format!("Goal:\n{goal}\n\nSteps:\n{}\nJSON only.", if hist.is_empty() { "None" } else { &hist });
                let raw = match core.call_ai(&api, &prompt, Some(&jpg)).await { Ok(r) => r, Err(e) => { core.log("error", e, &source); break; } };
                let (Some(s), Some(e)) = (raw.find('{'), raw.rfind('}')) else { core.log("error", "Invalid JSON.", &source); break; };
                let Ok(cmd) = serde_json::from_str::<Value>(&raw[s..=e]) else { core.log("error", "JSON parse failed.", &source); break; };
                let act = cmd["action"].as_str().unwrap_or("");
                if let Some(t) = cmd["thought"].as_str() { if !t.is_empty() { core.log("thought", format!("[{step}] {t}"), &source); } }
                if act == "done" { core.log("done", cmd["text"].as_str().unwrap_or("Done."), &source); break; }
                if act == "ask_user" { core.log("warn", cmd["text"].as_str().unwrap_or("Need confirmation."), &source); break; }
                let res = core.exec_action(&cmd, w, h);
                core.log("action", format!("[{step}] {res}"), &source);
                hist.push_str(&format!("Step {step}: {res}\n"));
                tokio::time::sleep(Duration::from_secs_f64(delay.clamp(0.2, 5.0))).await;
            }
            core.inner.lock().unwrap().current_task.clear();
            core.running.store(false, Ordering::SeqCst);
        });
    }
}

#[derive(Deserialize)] struct TokQ { token: String }
#[derive(Deserialize)] struct AuthIn { pin: String, device: Option<String> }
#[derive(Deserialize)] struct TaskIn { prompt: String }
#[derive(Deserialize)] struct ClickIn { x_norm: f64, y_norm: f64 }

async fn m_index() -> Html<&'static str> { Html(MOBILE_HTML) }
async fn m_auth(State(core): State<Core>, Json(b): Json<AuthIn>) -> Response {
    let mut st = core.inner.lock().unwrap();
    if b.pin.trim() != st.config["security"]["pin"].as_str().unwrap_or("") { return (StatusCode::UNAUTHORIZED, Json(json!({"error":"pin"}))).into_response(); }
    let tk = Uuid::new_v4().simple().to_string();
    let dev = b.device.unwrap_or_else(|| "Phone".into());
    st.sessions.insert(tk.clone(), SessionInfo { token: tk.clone(), device: dev.clone(), connected_at: now_hms() });
    if !st.config["security"]["require_screen_permission"].as_bool().unwrap_or(true) { st.approved_screens.insert(tk.clone()); }
    st.logs.push(LogItem { time: now_hms(), kind: "start".into(), source: "mobile".into(), message: format!("Connected: {dev}") });
    Json(json!({"token": tk})).into_response()
}
async fn m_status(State(core): State<Core>, Query(q): Query<TokQ>) -> Response {
    let st = core.inner.lock().unwrap();
    if !st.sessions.contains_key(&q.token) { return StatusCode::UNAUTHORIZED.into_response(); }
    let logs: Vec<&str> = st.logs.iter().rev().take(12).rev().map(|l| l.message.as_str()).collect();
    Json(json!({"running": core.running.load(Ordering::SeqCst), "task": st.current_task,
        "screen_allowed": st.approved_screens.contains(&q.token),
        "touch": st.config["security"]["allow_remote_touch"].as_bool().unwrap_or(false), "logs": logs})).into_response()
}
async fn m_req_screen(State(core): State<Core>, Query(q): Query<TokQ>) -> Response {
    let mut st = core.inner.lock().unwrap();
    let Some(s) = st.sessions.get(&q.token).cloned() else { return StatusCode::UNAUTHORIZED.into_response(); };
    if !st.config["security"]["require_screen_permission"].as_bool().unwrap_or(true) { st.approved_screens.insert(q.token); }
    else if !st.approved_screens.contains(&q.token) {
        st.pending_perms.push(PermReq { id: Uuid::new_v4().simple().to_string()[..8].into(), kind: "screen".into(),
            token: q.token, device: s.device, detail: "Requesting live screen broadcast".into() });
    }
    Json(json!({"ok": true})).into_response()
}
async fn m_task(State(core): State<Core>, Query(q): Query<TokQ>, Json(b): Json<TaskIn>) -> Response {
    let (pending, dev) = {
        let mut st = core.inner.lock().unwrap();
        let Some(s) = st.sessions.get(&q.token).cloned() else { return StatusCode::UNAUTHORIZED.into_response(); };
        let need = st.config["security"]["require_command_permission"].as_bool().unwrap_or(false);
        if need { st.pending_perms.push(PermReq { id: Uuid::new_v4().simple().to_string()[..8].into(), kind: "command".into(), token: q.token, device: s.device.clone(), detail: b.prompt.clone() }); }
        (need, s.device)
    };
    if !pending && !b.prompt.trim().is_empty() { core.spawn_task(b.prompt, format!("mobile:{dev}")); }
    Json(json!({"ok": true, "pending": pending})).into_response()
}
async fn m_stop(State(core): State<Core>, Query(q): Query<TokQ>) -> Response {
    if !core.inner.lock().unwrap().sessions.contains_key(&q.token) { return StatusCode::UNAUTHORIZED.into_response(); }
    core.stop.store(true, Ordering::SeqCst);
    Json(json!({"ok": true})).into_response()
}
async fn m_click(State(core): State<Core>, Query(q): Query<TokQ>, Json(b): Json<ClickIn>) -> Response {
    let ok = { let st = core.inner.lock().unwrap(); st.sessions.contains_key(&q.token) && st.approved_screens.contains(&q.token) && st.config["security"]["allow_remote_touch"].as_bool().unwrap_or(false) };
    if ok { if let Some((_, w, h)) = core.capture(128, 30) { core.exec_action(&json!({"action":"click","x":b.x_norm.clamp(0.0,1.0)*1000.0,"y":b.y_norm.clamp(0.0,1.0)*1000.0}), w, h); } }
    Json(json!({"ok": true})).into_response()
}
async fn m_stream(State(core): State<Core>, Query(q): Query<TokQ>) -> Response {
    if !core.inner.lock().unwrap().approved_screens.contains(&q.token) { return StatusCode::FORBIDDEN.into_response(); }
    let (tx, rx) = mpsc::channel::<Result<Bytes, Infallible>>(2);
    let tok = q.token;
    let rt = core.rt.clone();
    rt.spawn(async move {
        loop {
            let (fps, qual, alive) = {
                let st = core.inner.lock().unwrap();
                (st.config["security"]["stream_fps"].as_i64().unwrap_or(3).clamp(1, 10) as u64,
                 st.config["security"]["stream_quality"].as_i64().unwrap_or(58).clamp(30, 90) as i32,
                 st.sessions.contains_key(&tok) && st.approved_screens.contains(&tok))
            };
            if !alive { break; }
            if let Some((jpg, _, _)) = core.capture(1024, qual) {
                let mut pkt = format!("--frame\r\nContent-Type: image/jpeg\r\nContent-Length: {}\r\n\r\n", jpg.len()).into_bytes();
                pkt.extend_from_slice(&jpg); pkt.extend_from_slice(b"\r\n");
                if tx.send(Ok(Bytes::from(pkt))).await.is_err() { break; }
            }
            tokio::time::sleep(Duration::from_millis(1000 / fps)).await;
        }
    });
    Response::builder().status(StatusCode::OK).header(header::CONTENT_TYPE, "multipart/x-mixed-replace; boundary=frame").body(Body::from_stream(ReceiverStream::new(rx))).unwrap()
}

fn ret_str(s: String) -> *mut c_char { CString::new(s).unwrap_or_default().into_raw() }
fn in_str<'a>(p: *const c_char) -> &'a str { if p.is_null() { "" } else { unsafe { CStr::from_ptr(p).to_str().unwrap_or("") } } }

#[unsafe(no_mangle)] pub extern "C" fn vd_free_string(ptr: *mut c_char) { if !ptr.is_null() { unsafe { drop(CString::from_raw(ptr)); } } }
#[unsafe(no_mangle)] pub extern "C" fn vd_init(cb: VdNativeCallbacks) -> c_int {
    if CORE.get().is_some() { return 1; }
    let rt = Arc::new(tokio::runtime::Builder::new_multi_thread().enable_all().build().unwrap());
    let cfg = load_cfg();
    let port = cfg["security"]["port"].as_u64().unwrap_or(8765) as u16;
    let core = Core {
        cb, rt: rt.clone(), http: reqwest::Client::builder().timeout(Duration::from_secs(45)).build().unwrap(),
        inner: Arc::new(Mutex::new(Inner { config: cfg, current_task: String::new(), logs: Vec::new(),
            sessions: HashMap::new(), approved_screens: HashSet::new(), pending_perms: Vec::new() })),
        running: Arc::new(AtomicBool::new(false)), stop: Arc::new(AtomicBool::new(false)),
    };
    let s = core.clone();
    rt.spawn(async move {
        let app = Router::new().route("/", get(m_index)).route("/mobile", get(m_index))
            .route("/api/auth", post(m_auth)).route("/api/status", get(m_status))
            .route("/api/request-screen", post(m_req_screen)).route("/api/task", post(m_task))
            .route("/api/stop", post(m_stop)).route("/api/click", post(m_click))
            .route("/api/stream", get(m_stream)).with_state(s);
        if let Ok(l) = tokio::net::TcpListener::bind(("0.0.0.0", port)).await { let _ = axum::serve(l, app).await; }
    });
    let _ = CORE.set(core); 1
}
#[unsafe(no_mangle)] pub extern "C" fn vd_get_config_json() -> *mut c_char {
    ret_str(CORE.get().map(|c| c.inner.lock().unwrap().config.to_string()).unwrap_or_else(|| "{}".into()))
}
#[unsafe(no_mangle)] pub extern "C" fn vd_set_config_json(patch: *const c_char) -> c_int {
    let Some(c) = CORE.get() else { return 0; };
    let Ok(v) = serde_json::from_str::<Value>(in_str(patch)) else { return 0; };
    let mut st = c.inner.lock().unwrap(); merge_json(&mut st.config, &v); save_cfg(&st.config); 1
}
#[unsafe(no_mangle)] pub extern "C" fn vd_get_state_json() -> *mut c_char {
    let Some(c) = CORE.get() else { return ret_str("{}".into()); };
    let st = c.inner.lock().unwrap();
    ret_str(json!({ "running": c.running.load(Ordering::SeqCst), "task": st.current_task,
        "logs": st.logs, "sessions": st.sessions.values().cloned().collect::<Vec<_>>(),
        "pending_perms": st.pending_perms,
        "local_url": format!("http://{}:{}/mobile", local_ip(), st.config["security"]["port"].as_u64().unwrap_or(8765)) }).to_string())
}
#[unsafe(no_mangle)] pub extern "C" fn vd_run_task(p: *const c_char, s: *const c_char) -> c_int {
    let Some(c) = CORE.get() else { return 0; };
    let g = in_str(p).trim().to_string(); if g.is_empty() { return 0; }
    c.spawn_task(g, in_str(s).to_string()); 1
}
#[unsafe(no_mangle)] pub extern "C" fn vd_stop_task() { if let Some(c) = CORE.get() { c.stop.store(true, Ordering::SeqCst); } }
#[unsafe(no_mangle)] pub extern "C" fn vd_clear_logs() { if let Some(c) = CORE.get() { c.inner.lock().unwrap().logs.clear(); } }
#[unsafe(no_mangle)] pub extern "C" fn vd_decide_permission(id: *const c_char, allow: c_int) -> c_int {
    let Some(c) = CORE.get() else { return 0; };
    let pid = in_str(id); let mut cmd = None;
    {
        let mut st = c.inner.lock().unwrap();
        let Some(pos) = st.pending_perms.iter().position(|x| x.id == pid) else { return 0; };
        let req = st.pending_perms.remove(pos);
        if allow != 0 {
            if req.kind == "screen" { st.approved_screens.insert(req.token); }
            else { cmd = Some((req.detail, req.device)); }
        }
    }
    if let Some((g, d)) = cmd { c.spawn_task(g, format!("mobile:{d}")); } 1
}
#[unsafe(no_mangle)] pub extern "C" fn vd_regen_pin() -> *mut c_char {
    let Some(c) = CORE.get() else { return ret_str("".into()); };
    let pin = gen_pin(); let mut st = c.inner.lock().unwrap();
    st.config["security"]["pin"] = json!(pin); st.sessions.clear(); st.approved_screens.clear(); save_cfg(&st.config); ret_str(pin)
}
#[unsafe(no_mangle)] pub extern "C" fn vd_revoke_sessions() {
    if let Some(c) = CORE.get() { let mut st = c.inner.lock().unwrap(); st.sessions.clear(); st.approved_screens.clear(); st.pending_perms.clear(); }
}
#[unsafe(no_mangle)] pub extern "C" fn vd_test_api(o: *const c_char) -> *mut c_char {
    let Some(c) = CORE.get() else { return ret_str(r#"{"ok":false,"msg":"Not ready"}"#.into()); };
    let mut api = c.inner.lock().unwrap().config["api"].clone();
    if let Ok(v) = serde_json::from_str::<Value>(in_str(o)) { merge_json(&mut api, &v); }
    match c.rt.block_on(c.call_ai(&api, r#"Reply with {"action":"done","text":"ok"}"#, None)) {
        Ok(_) => ret_str(json!({"ok":true,"msg":"Connection succeeded!"}).to_string()),
        Err(e) => ret_str(json!({"ok":false,"msg":e}).to_string()),
    }
}
#[unsafe(no_mangle)] pub extern "C" fn vd_get_qr_matrix_json() -> *mut c_char {
    let Some(c) = CORE.get() else { return ret_str("{}".into()); };
    let (pub_u, port) = {
        let st = c.inner.lock().unwrap();
        (st.config["security"]["public_url"].as_str().unwrap_or("").trim().to_string(),
         st.config["security"]["port"].as_u64().unwrap_or(8765))
    };
    let url = if pub_u.is_empty() { format!("http://{}:{}/mobile", local_ip(), port) } else { format!("{}/mobile", pub_u.trim_end_matches('/')) };
    let Ok(code) = QrCode::new(url.as_bytes()) else { return ret_str("{}".into()); };
    let bits: String = code.to_colors().iter().map(|c| if *c == Color::Dark { '1' } else { '0' }).collect();
    ret_str(json!({"size": code.width(), "bits": bits, "url": url}).to_string())
}