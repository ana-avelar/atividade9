/* ==========================================================
   Monitoramento Industrial - MQTT (HiveMQ via WebSocket) + Chart.js
   Use o MESMO prefixo do industrial.ino
   ========================================================== */

const BROKER_URL = "wss://broker.hivemq.com:8884/mqtt";
const PREFIXO = "industrial/lavinia"; // <- igual ao do ESP32

const T = {
  rpm: `${PREFIXO}/rpm`,
  estado: `${PREFIXO}/estado/emergencia`, // "1" ativa | "0" normal
  eventos: `${PREFIXO}/eventos`,
  cmd: `${PREFIXO}/cmd/emergencia`,       // "ON" | "OFF"
};

const RPM_PERIGOSO = 2400;
const MAX_PONTOS = 30;
const $ = (id) => document.getElementById(id);
const agora = () => new Date().toLocaleTimeString("pt-BR");

// ---------- Feedback ----------
let toastTimer;
function toast(msg, tipo = "") {
  const t = $("toast");
  t.textContent = msg;
  t.className = "toast" + (tipo ? ` toast--${tipo}` : "");
  t.hidden = false;
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => (t.hidden = true), 3500);
}

function setConexao(estado) {
  const dot = $("status-dot");
  dot.classList.remove("is-off", "is-wait");
  if (estado === "on") $("status-texto").textContent = "Conectado ao broker";
  else if (estado === "wait") { dot.classList.add("is-wait"); $("status-texto").textContent = "Conectando ao broker..."; }
  else { dot.classList.add("is-off"); $("status-texto").textContent = "Sem conexão com o broker"; }
}

function addEvento(texto) {
  const ul = $("lista-eventos");
  const li = document.createElement("li");
  const time = document.createElement("time");
  time.dateTime = new Date().toISOString();
  time.textContent = new Date().toLocaleTimeString("pt-BR", { hour: "2-digit", minute: "2-digit", second: "2-digit" });
  const p = document.createElement("p");
  p.textContent = texto;
  li.append(time, p);
  ul.prepend(li);
  while (ul.children.length > 10) ul.lastElementChild.remove();
}

// ---------- Gráfico ----------
const corOk = getComputedStyle(document.documentElement).getPropertyValue("--ok").trim() || "#0e6b52";
const corWarn = getComputedStyle(document.documentElement).getPropertyValue("--warn").trim() || "#a64b06";

const grafico = new Chart($("grafico"), {
  type: "line",
  data: {
    labels: [],
    datasets: [
      { label: "RPM", data: [], borderColor: corOk, backgroundColor: "rgba(14,107,82,0.15)", fill: true, tension: 0.3, pointRadius: 3 },
      { label: "Limite de segurança (2.400)", data: [], borderColor: corWarn, borderDash: [6, 6], pointRadius: 0, fill: false },
    ],
  },
  options: {
    responsive: true,
    maintainAspectRatio: false,
    animation: false,
    scales: { y: { min: 0, max: 3000, title: { display: true, text: "RPM" } } },
  },
});

function pontoGrafico(rpm) {
  grafico.data.labels.push(agora());
  grafico.data.datasets[0].data.push(rpm);
  grafico.data.datasets[1].data.push(RPM_PERIGOSO);
  if (grafico.data.labels.length > MAX_PONTOS) {
    grafico.data.labels.shift();
    grafico.data.datasets.forEach((d) => d.data.shift());
  }
  grafico.update();
}

// ---------- Cards ----------
let emergenciaAtiva = false;
let rpmAnterior = null;

function atualizarRPM(rpm) {
  const dado = $("rpm-valor");
  dado.value = String(rpm);
  dado.textContent = rpm.toLocaleString("pt-BR");

  const meter = $("rpm-meter");
  meter.value = rpm;
  meter.textContent = `${rpm} RPM`;

  const perigo = rpm >= RPM_PERIGOSO;
  const badge = $("rpm-badge");
  badge.className = "badge " + (perigo ? "badge--warn" : "badge--ok");
  badge.textContent = perigo ? "Acima do limite" : "Dentro do limite";
  $("card-rpm").classList.toggle("card--alert", perigo);

  if (perigo && rpmAnterior !== null && rpmAnterior < RPM_PERIGOSO) {
    toast("Alerta: RPM acima do limite de segurança!", "erro");
  }
  rpmAnterior = rpm;

  pontoGrafico(rpm);
  resumo();
}

function atualizarEmergencia(ativa) {
  emergenciaAtiva = ativa;
  const dado = $("emerg-valor");
  dado.value = ativa ? "1" : "0";
  dado.textContent = ativa ? "ATIVA" : "Normal";

  const badge = $("emerg-badge");
  badge.className = "badge " + (ativa ? "badge--warn" : "badge--ok");
  badge.textContent = ativa ? "Máquina parada" : "Operação normal";
  $("card-emergencia").classList.toggle("card--alert", ativa);

  $("btn-emergencia").disabled = false;
  $("btn-rearmar").disabled = false;
  resumo();
}

function resumo() {
  $("titulo-resumo").textContent = emergenciaAtiva
    ? "Emergência ativa: máquina parada"
    : "Operação normal";
  $("resumo-detalhe").textContent = `Última atualização às ${agora()}.`;
}

// ---------- MQTT ----------
setConexao("wait");
const client = mqtt.connect(BROKER_URL, {
  clientId: "painel-ind-" + Math.random().toString(16).slice(2, 10),
  reconnectPeriod: 3000,
  connectTimeout: 10000,
});

client.on("connect", () => {
  setConexao("on");
  toast("Conectado ao HiveMQ", "ok");
  client.subscribe([T.rpm, T.estado, T.eventos], (err) => err && toast("Erro ao assinar tópicos", "erro"));
});
client.on("reconnect", () => setConexao("wait"));
client.on("offline", () => setConexao("off"));
client.on("close", () => setConexao("off"));
client.on("error", (e) => { console.error(e); setConexao("off"); });

client.on("message", (topic, payload) => {
  const msg = payload.toString().trim();

  if (topic === T.rpm) {
    const v = parseInt(msg, 10);
    if (!Number.isNaN(v)) atualizarRPM(v);
  } else if (topic === T.estado) {
    atualizarEmergencia(msg === "1");
  } else if (topic === T.eventos) {
    addEvento(msg);
    toast(msg, msg.toLowerCase().includes("negado") ? "erro" : "ok");
  }
});

// ---------- Botões ----------
function enviar(cmd, botao) {
  if (!client.connected) { toast("Sem conexão: comando não enviado", "erro"); return; }
  botao.disabled = true;
  client.publish(T.cmd, cmd, { qos: 1 }, (err) => {
    if (err) { botao.disabled = false; toast("Falha ao enviar comando", "erro"); }
    else toast(`Comando enviado: ${cmd === "ON" ? "acionar emergência" : "rearmar"}`);
  });
  setTimeout(() => { botao.disabled = false; }, 3000);
}

$("btn-emergencia").addEventListener("click", (e) => enviar("ON", e.currentTarget));
$("btn-rearmar").addEventListener("click", (e) => enviar("OFF", e.currentTarget));
