// WebPage.h — página de control que sirve SPYS en http://<ip>/
#pragma once

static const char WEB_PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="es"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>SPYS</title>
<style>
:root{--bg:#f4f4f2;--card:#fff;--fg:#1d1d1f;--mut:#6e6e73;--line:#e2e2e0;--acc:#2f6fdb;--ok:#1e8e3e;--warn:#b26a00;--bad:#c5221f;--sleep:#6b4fbb}
@media (prefers-color-scheme:dark){:root{--bg:#141416;--card:#1f1f22;--fg:#f2f2f2;--mut:#a1a1a6;--line:#333336;--acc:#5b8ff0;--ok:#4cc26a;--warn:#e3a33b;--bad:#f2726f;--sleep:#a48cf0}}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--fg);font:15px/1.45 -apple-system,system-ui,sans-serif}
main{max-width:760px;margin:0 auto;padding:16px}h1{font-size:20px;margin:4px 0 12px}h2{font-size:15px;margin:0 0 10px}
.card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:14px;margin-bottom:12px}
.pills{display:flex;flex-wrap:wrap;gap:6px;margin-bottom:12px}.pill{font-size:12px;padding:3px 9px;border-radius:99px;border:1px solid var(--line);color:var(--mut)}
.pill.ok{color:var(--ok);border-color:var(--ok)}.pill.bad{color:var(--bad);border-color:var(--bad)}
.state{font-size:30px;font-weight:700;letter-spacing:.5px}.VACIA{color:var(--mut)}.DESPIERTO{color:var(--ok)}.DORMIDO{color:var(--sleep)}
[hidden]{display:none!important}.sim{background:var(--warn);color:#fff;border-radius:8px;padding:8px 10px;margin-top:10px;display:flex;justify-content:space-between;align-items:center;gap:8px}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(110px,1fr));gap:8px}.kv{border:1px solid var(--line);border-radius:8px;padding:6px 8px}
.kv b{display:block;font-size:17px}.kv span{font-size:12px;color:var(--mut)}
button{font:inherit;border:1px solid var(--line);background:var(--card);color:var(--fg);border-radius:8px;padding:8px 12px;cursor:pointer}
button.pri{background:var(--acc);border-color:var(--acc);color:#fff}button:disabled{opacity:.5}
.row{display:flex;flex-wrap:wrap;gap:8px;align-items:center}.mut{color:var(--mut);font-size:13px}
label{display:block;margin:8px 0 3px;font-size:13px;color:var(--mut)}input[type=text],input[type=time],input[type=password],select{font:inherit;width:100%;padding:7px 9px;border:1px solid var(--line);border-radius:8px;background:var(--bg);color:var(--fg)}
.chk{display:flex;gap:8px;align-items:center;color:var(--fg);font-size:14px}.two{display:grid;grid-template-columns:1fr 1fr;gap:8px}
#log{background:var(--bg);border:1px solid var(--line);border-radius:8px;padding:8px;height:260px;overflow:auto;font:12px/1.4 ui-monospace,Menlo,monospace;white-space:pre-wrap;word-break:break-word}
progress{width:100%}
.chips{display:flex;flex-wrap:wrap;gap:6px;margin-bottom:8px}.chip{font-size:13px;padding:4px 10px;border-radius:99px}.chip.on{background:var(--acc);border-color:var(--acc);color:#fff}
#events{max-height:360px;overflow:auto}.ev{display:grid;grid-template-columns:64px 1fr;gap:8px;padding:6px 0;border-top:1px solid var(--line)}
.ev:first-child{border-top:0}.ev time{color:var(--mut);font-variant-numeric:tabular-nums;font-size:13px}.ev .day{display:block;font-size:11px}
.tag{display:inline-block;font-size:11px;padding:0 6px;border-radius:4px;margin-right:6px;border:1px solid var(--line);color:var(--mut)}
.tag.hab{color:var(--ok);border-color:var(--ok)}.tag.tv{color:var(--sleep);border-color:var(--sleep)}.tag.sis{color:var(--warn);border-color:var(--warn)}
.tag.sue{color:var(--acc);border-color:var(--acc)}.tag.cai{color:#fff;background:var(--bad);border-color:var(--bad)}
.kv small{display:block;font-size:11px;color:var(--mut)}.hooks input{margin-bottom:2px}.hk{display:grid;grid-template-columns:1fr auto;gap:6px;align-items:end}
</style></head><body><main>
<h1>SPYS <span class="mut" style="font-weight:400">· sensor de la habitación</span></h1>
<div class="pills"><span class="pill" id="pHk">HomeKit…</span><span class="pill" id="pRadar">Radar…</span><span class="pill" id="pClock">Hora…</span><span class="pill" id="pNight">Noche…</span><span class="pill" id="pMode">Modo…</span></div>

<div class="card"><h2>Estado</h2>
<div class="state" id="state">…</div><div class="mut" id="stateHint"></div>
<div class="mut" id="nightLive" hidden></div><div class="sim" id="fallBox" hidden style="background:var(--bad)"><b>Posible caída detectada</b></div>
<div class="sim" id="sim" hidden><span id="simText"></span><button onclick="sim('real')">Volver a modo real</button></div>
</div>

<div class="card"><h2>Eventos de las últimas 24 horas</h2>
<div class="chips"><button class="chip on" data-f="">Todos</button><button class="chip" data-f="hab">Habitación</button><button class="chip" data-f="tv">TV</button><button class="chip" data-f="sue">Sueño</button><button class="chip" data-f="cai">Caídas</button><button class="chip" data-f="sis">Sistema</button></div>
<div id="events"><span class="mut">Cargando…</span></div></div>

<div class="card"><h2>Lecturas del radar</h2><div class="grid" id="raw"></div>
<p class="mut">Pulso y respiración son orientativos (no son un dato médico) y solo llegan en modo sueño. Si un dato deja de actualizarse se sigue mostrando, con su antigüedad.</p></div>

<div class="card"><h2>Zona de la cama</h2>
<div class="mut" id="bedInfo">…</div>
<div class="row" style="margin-top:8px"><button onclick="markBed()">Marcar la cama (acuéstate 20 s)</button><button onclick="act('/api/bed/clear')">Borrar zona</button></div>
<p class="mut">Acuéstate en tu sitio habitual y pulsa el botón: SPYS promedia la posición que da el radar durante 20 s. Funciona en modo sueño (de noche). El radar sigue a <b>una sola persona</b>: con dos, la posición es la de quien más se mueve.</p></div>

<div class="card"><h2>Simular un evento</h2>
<p class="mut">El estado simulado se envía a HomeKit como si fuera real y el radar se ignora mientras dura la simulación.</p>
<div class="row" style="margin-bottom:8px">
<button onclick="sim('entrar')">Entrar en la habitación</button><button onclick="sim('salir')">Salir de la habitación</button>
<button onclick="sim('dormir')">Dormirse</button><button onclick="sim('despertar')">Despertarse</button></div>
<div class="two"><div><label>Duración</label><select id="simMins"><option value="2">2 min</option><option value="5">5 min</option><option value="10" selected>10 min</option><option value="30">30 min</option></select></div>
<div><label>&nbsp;</label><span class="chk"><input type="checkbox" id="simNight"> Tratar como si fuera de noche</span></div></div>
</div>

<div class="card"><h2>TV Recámara</h2>
<div class="mut" id="tvInfo">…</div>
<div class="row" style="margin-top:8px"><button onclick="act('/api/tv/off')">Apagar ahora</button><button onclick="act('/api/tv/check')">Comprobar estado</button><button onclick="act('/api/tv/pair')">Autorizar SPYS</button></div>
<p class="mut">El resultado aparece en el registro de abajo. Para autorizar, el TV tiene que estar encendido y hay que aceptar el aviso en pantalla.</p>
</div>

<div class="card"><h2>Ajustes</h2>
<form id="cfg" onsubmit="saveCfg(event)">
<span class="chk"><input type="checkbox" id="tvEnabled"> Apagar el TV cuando me duerma dentro del horario</span>
<label>IP del TV</label><input type="text" id="tvIp" inputmode="decimal" placeholder="192.168.1.16">
<div class="two"><div><label>Desde</label><input type="time" id="nStart"></div><div><label>Hasta</label><input type="time" id="nEnd"></div></div>
<p class="mut">Si "desde" y "hasta" son iguales, cuenta como todo el día.</p>
<h2 style="margin-top:14px">Caídas y cama</h2>
<span class="chk"><input type="checkbox" id="fallEnabled"> De día (fuera del horario nocturno), radar en modo caídas</span>
<div class="two"><div><label>Altura del radar sobre el suelo (cm)</label><input type="text" inputmode="numeric" id="installHeight"></div>
<div><label>Sensibilidad de caídas</label><select id="fallSens"><option value="0">0 · baja</option><option value="1">1</option><option value="2">2</option><option value="3">3 · alta</option></select></div></div>
<label>Radio de la zona de la cama (cm)</label><input type="text" inputmode="numeric" id="bedR">
<p class="mut">Cambiar de modo tarda unos 25 s sin datos del radar. La detección de caídas está pensada para el radar en el techo; en la pared puede fallar.</p>
<label>Contraseña de esta página (usuario: admin)</label><input type="password" id="pass" placeholder="sin cambios" autocomplete="new-password">
<span class="chk" style="margin-top:6px"><input type="checkbox" id="passClear"> Quitar la contraseña</span>
<div class="row" style="margin-top:10px"><button class="pri" type="submit">Guardar</button><span class="mut" id="cfgMsg"></span></div>
</form></div>

<div class="card"><h2>Webhooks</h2>
<p class="mut">URL a la que SPYS hace un POST en cada evento (vacía = sin aviso). Sirve para IFTTT, Home Assistant, Node-RED, ntfy… En la URL puedes usar <code>{evento}</code> y <code>{texto}</code>.</p>
<form id="hooks" class="hooks" onsubmit="saveHooks(event)"><div id="hookList"></div>
<label>Formato</label><select id="hookJson"><option value="1">JSON (evento, texto, hora, value1-3 para IFTTT)</option><option value="0">Texto plano (ntfy)</option></select>
<div class="row" style="margin-top:10px"><button class="pri" type="submit">Guardar webhooks</button><span class="mut" id="hookMsg"></span></div></form></div>

<div class="card"><h2>Actualizar firmware</h2>
<p class="mut">Sube el archivo <code>SPYS.ino.bin</code> de la carpeta build. SPYS se reinicia al terminar y conserva el emparejamiento con HomeKit y los ajustes.</p>
<div class="row"><input type="file" id="fw" accept=".bin"><button class="pri" onclick="upload()">Subir</button></div>
<progress id="fwProg" max="100" value="0" hidden></progress><div class="mut" id="fwMsg"></div>
</div>

<div class="card"><h2>Registro</h2><div id="log"></div>
<p class="mut" id="ver"></p></div>
</main>
<script>
const $=id=>document.getElementById(id);let logSeq=0,cfgLoaded=false;
const MOV={0:'nada',1:'quieto',2:'activo'},SL={0:'profundo',1:'ligero',2:'despierto',3:'—'};
function pill(el,txt,ok){el.textContent=txt;el.className='pill'+(ok===true?' ok':ok===false?' bad':'')}
async function api(url,opt){const r=await fetch(url,opt);if(!r.ok)throw new Error(await r.text()||r.status);return r.headers.get('content-type')?.includes('json')?r.json():r.text()}
async function refresh(){try{const s=await api('/api/status');
pill($('pHk'),s.matter.online?'HomeKit en línea':s.matter.commissioned?'HomeKit sin conexión':'Sin emparejar',s.matter.online);
pill($('pRadar'),s.radar.ok?'Radar OK':'Radar sin respuesta',s.radar.ok);
pill($('pClock'),s.clock,s.clock!=='sin hora'?undefined:false);pill($('pNight'),s.isNight?'Es de noche':'Es de día');
pill($('pMode'),{sueno:'Radar: modo sueño',caidas:'Radar: modo caídas',cambiando:'Radar cambiando de modo'}[s.mode]||'Radar: modo ?',s.mode==='cambiando'?false:undefined);
$('fallBox').hidden=!s.fall.now;$('nightLive').hidden=!s.night;if(s.night)$('nightLive').textContent=`Noche en curso: ${Math.floor(s.night.min/60)} h ${s.night.min%60} min dormido, ${s.night.wakes} despertares, ${s.night.notes} cambios destacados`;
$('state').textContent=s.state;$('state').className='state '+s.state;
$('stateHint').textContent={VACIA:'Nadie en la habitación',DESPIERTO:'Sensor "Habitación" ocupado',DORMIDO:'Sensor "Dormido" ocupado'}[s.state]||'';
$('sim').hidden=!s.sim.active;if(s.sim.active)$('simText').textContent='Simulación activa: quedan '+Math.ceil(s.sim.left/60)+' min'+(s.sim.night?' · como si fuera de noche':'');
const r=s.radar.raw,vt=s.vital,ago=a=>a==null?'nunca':a<60?`hace ${a} s`:a<3600?`hace ${Math.round(a/60)} min`:`hace ${Math.round(a/3600)} h`;
const RS={1:'normal',2:'rápida',3:'lenta',4:'no detectada'};
$('raw').innerHTML=[['Presencia',r.presencia?'Sí':'No'],['Movimiento',MOV[r.movimiento]??r.movimiento],['Intensidad',r.rango],['Distancia',r.distancia+' cm'],['Sueño',SL[r.sueno]??r.sueno],
['En la cama',(s.bed.now?'Sí':'No'),'radar: '+(r.enCama?'sí':'no')+(s.bed.set?' · zona: '+(s.bed.zone?'dentro':'fuera'):'')],
['Respiración',vt.resp?vt.resp+' /min':'—',ago(vt.respEdad)+(RS[vt.respEstado]?' · '+RS[vt.respEstado]:'')],['Pulso',vt.pulso?vt.pulso+' /min':'—',ago(vt.pulsoEdad)],
['Posición',s.pos.edad==null?'—':`${s.pos.x}, ${s.pos.y} cm`,s.pos.edad==null?'sin datos':ago(s.pos.edad)],['Caída',s.fall.now?'¡Sí!':'No',s.mode==='caidas'?'vigilando':'solo de día']]
.map(([k,v,sub])=>`<div class="kv"><span>${k}</span><b>${v}</b>${sub?`<small>${sub}</small>`:''}</div>`).join('');
$('bedInfo').textContent=s.bed.set?`Zona guardada en x ${s.bed.x}, y ${s.bed.y} cm con radio ${s.bed.r} cm · ahora ${s.bed.zone?'dentro':'fuera'} de la zona`:'Sin zona: "en la cama" usa solo el dato del radar.';
$('tvInfo').textContent=`IP ${s.tv.ip} · ${s.tv.paired?'SPYS autorizado':'SPYS sin autorizar'} · apagado automático ${s.cfg.tvEnabled?'activado de '+s.cfg.nightStart+' a '+s.cfg.nightEnd:'desactivado'}`;
$('ver').textContent=`IP ${s.ip} · Wi-Fi ${s.rssi} dBm · encendida hace ${Math.round(s.uptime/60)} min · firmware ${s.version}`;
if(!cfgLoaded){cfgLoaded=true;$('tvEnabled').checked=s.cfg.tvEnabled;$('tvIp').value=s.cfg.tvIp;$('nStart').value=s.cfg.nightStart;$('nEnd').value=s.cfg.nightEnd;
$('fallEnabled').checked=s.cfg.fallEnabled;$('installHeight').value=s.cfg.installHeight;$('fallSens').value=s.cfg.fallSens;$('bedR').value=s.cfg.bedR}
}catch(e){pill($('pHk'),'Sin conexión con SPYS',false)}}
let logBusy=false;async function pollLog(){if(logBusy)return;logBusy=true;try{const l=await api('/api/log?since='+logSeq);if(l.lines.length&&l.seq>logSeq){const el=$('log'),bottom=el.scrollTop+el.clientHeight>=el.scrollHeight-20;el.textContent+=l.lines.join('\n')+'\n';if(bottom)el.scrollTop=el.scrollHeight}logSeq=l.seq}catch(e){}finally{logBusy=false}}
async function sim(ev){try{await api('/api/sim',{method:'POST',body:new URLSearchParams({ev,mins:$('simMins').value,night:$('simNight').checked?1:0})});refresh()}catch(e){alert(e.message)}}
async function act(url){try{await api(url,{method:'POST'})}catch(e){alert(e.message)}}
async function saveCfg(e){e.preventDefault();const b=new URLSearchParams({tvEnabled:$('tvEnabled').checked?1:0,tvIp:$('tvIp').value.trim(),nStart:$('nStart').value,nEnd:$('nEnd').value,
fallEnabled:$('fallEnabled').checked?1:0,installHeight:$('installHeight').value.trim(),fallSens:$('fallSens').value,bedR:$('bedR').value.trim()});
if($('passClear').checked)b.set('passClear','1');else if($('pass').value)b.set('pass',$('pass').value);
try{await api('/api/config',{method:'POST',body:b});$('cfgMsg').textContent='Guardado';$('pass').value='';$('passClear').checked=false;cfgLoaded=false;refresh()}catch(e){$('cfgMsg').textContent='Error: '+e.message}}
function upload(){const f=$('fw').files[0];if(!f){alert('Elige el archivo .bin');return}const x=new XMLHttpRequest(),fd=new FormData();fd.append('firmware',f);
$('fwProg').hidden=false;x.upload.onprogress=e=>{if(e.lengthComputable)$('fwProg').value=e.loaded*100/e.total};
x.onload=()=>{$('fwMsg').textContent=x.status==200?'Actualizado. Reiniciando… la página se recargará sola.':'Error: '+x.responseText;if(x.status==200)setTimeout(()=>location.reload(),20000)};
x.onerror=()=>{$('fwMsg').textContent='Error de conexión durante la subida'};x.open('POST','/update');x.send(fd);$('fwMsg').textContent='Subiendo…'}
let evData=[],evFilter='',evSeq=-1;const TAG={hab:'Habitación',tv:'TV',sis:'Sistema',sue:'Sueño',cai:'Caída'};
const HOOKS={entrar:'Entra en la habitación',salir:'Sale de la habitación',dormir:'Se duerme',despertar:'Se despierta',acostarse:'Se acuesta',levantarse:'Se levanta',caida:'Posible caída',resumen:'Resumen de la noche'};
async function loadHooks(){try{const h=await api('/api/hooks');$('hookList').innerHTML=Object.keys(HOOKS).map(k=>`<label>${HOOKS[k]}</label><div class="hk"><input type="text" id="hk_${k}" placeholder="https://…" value="${esc(h.hooks[k]||'').replace(/"/g,'&quot;')}"><button type="button" onclick="testHook('${k}')">Probar</button></div>`).join('');$('hookJson').value=h.json?'1':'0'}catch(e){}}
async function saveHooks(e){e.preventDefault();const b=new URLSearchParams({json:$('hookJson').value});Object.keys(HOOKS).forEach(k=>b.set(k,$('hk_'+k).value.trim()));
try{await api('/api/hooks',{method:'POST',body:b});$('hookMsg').textContent='Guardado'}catch(e){$('hookMsg').textContent='Error: '+e.message}}
async function testHook(k){try{await api('/api/hooks/test',{method:'POST',body:new URLSearchParams({ev:k})});$('hookMsg').textContent='Prueba enviada: mira el registro'}catch(e){$('hookMsg').textContent='Error: '+e.message}}
async function markBed(){if(!confirm('Acuéstate en tu sitio habitual. SPYS medirá tu posición durante 20 s.'))return;act('/api/bed/mark')}
function esc(t){return t.replace(/[&<>]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;'})[c])}
function renderEvents(){const today=new Date().toDateString(),list=evData.filter(e=>!evFilter||e.c===evFilter);
$('events').innerHTML=list.length?list.map(e=>{const d=e.t?new Date(e.t*1000):null;
const time=d?d.toLocaleTimeString('es',{hour:'2-digit',minute:'2-digit'}):'—',day=d&&d.toDateString()!==today?'<span class="day">ayer</span>':'';
return `<div class="ev"><time>${time}${day}</time><div><span class="tag ${e.c}">${TAG[e.c]||e.c}</span>${esc(e.m)}</div></div>`}).join(''):'<span class="mut">Sin eventos en las últimas 24 horas.</span>'}
async function pollEvents(){try{const r=await api('/api/events');if(r.seq!==evSeq||!evData.length){evSeq=r.seq;evData=r.events;renderEvents()}}catch(e){}}
document.querySelectorAll('.chip').forEach(b=>b.onclick=()=>{document.querySelectorAll('.chip').forEach(x=>x.classList.toggle('on',x===b));evFilter=b.dataset.f;renderEvents()});
refresh();pollLog();pollEvents();loadHooks();setInterval(refresh,2000);setInterval(pollLog,2000);setInterval(pollEvents,5000);
</script></body></html>)HTML";
