/* ==========================================================
   Smart Lock - MQTT (HiveMQ via WebSocket) + Chart.js
   Use o MESMO prefixo do smart-lock.ino
   ========================================================== */

const BROKER_URL = "wss://broker.hivemq.com:8884/mqtt";
const PREFIXO = "smartlock/lavinia"; // <- igual ao do ESP32

const T = {
  status: `${PREFIXO}/status`, // "1" aberta | "0" trancada
  evento: `${PREFIXO}/evento`, // texto
  cmd: `${PREFIXO}/cmd`,       // "ABRIR" | "FECHAR"
};

const MAX_PONTOS = 40;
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
  toastTimer = setTimeout(() => (t.hidden = true), 3000);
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

// ---------- Gráfico (degraus: 0 = trancada, 1 = aberta) ----------
const grafico = new Chart($("grafico"), {
  type: "line",
  data: {
    labels: [],
    datasets: [{
      label: "Estado da fechadura",
      data: [],
      stepped: true,
      borderColor: getComputedStyle(document.documentElement).getPropertyValue("--ok").trim() || "#0e6b52",
      backgroundColor: "rgba(14,107,82,0.15)",
      fill: true,
      pointRadius: 4,
    }],
  },
  options: {
    responsive: true,
    maintainAspectRatio: false,
    animation: false,
    scales: {
      y: {
        min: -0.1, max: 1.1,
        ticks: { stepSize: 1, callback: (v) => (v === 1 ? "Aberta" : v === 0 ? "Trancada" : "") },
      },
    },
  },
});

function pontoGrafico(valor) {
  grafico.data.labels.push(agora());
  grafico.data.datasets[0].data.push(valor);
  if (grafico.data.labels.length > MAX_PONTOS) {
    grafico.data.labels.shift();
    grafico.data.datasets[0].data.shift();
  }
  grafico.update();
}

// ---------- Estado ----------
let estadoAtual = null;

function aplicarEstado(aberta) {
  const mudou = estadoAtual !== aberta;
  estadoAtual = aberta;

  const dado = $("estado-valor");
  dado.value = aberta ? "1" : "0";
  dado.textContent = aberta ? "Aberta" : "Trancada";

  const badge = $("estado-badge");
  badge.className = "badge " + (aberta ? "badge--warn" : "badge--ok");
  badge.textContent = aberta ? "Destrancada" : "Protegida";

  $("titulo-resumo").textContent = aberta ? "A fechadura está aberta" : "A fechadura está trancada";
  $("resumo-detalhe").textContent = `Última atualização às ${agora()}.`;

  $("btn-abrir").disabled = false;
  $("btn-fechar").disabled = false;

  if (mudou) pontoGrafico(aberta ? 1 : 0);
}

// ---------- MQTT ----------
setConexao("wait");
const client = mqtt.connect(BROKER_URL, {
  clientId: "painel-lock-" + Math.random().toString(16).slice(2, 10),
  reconnectPeriod: 3000,
  connectTimeout: 10000,
});

client.on("connect", () => {
  setConexao("on");
  toast("Conectado ao HiveMQ", "ok");
  client.subscribe([T.status, T.evento], (err) => err && toast("Erro ao assinar tópicos", "erro"));
});
client.on("reconnect", () => setConexao("wait"));
client.on("offline", () => setConexao("off"));
client.on("close", () => setConexao("off"));
client.on("error", (e) => { console.error(e); setConexao("off"); });

client.on("message", (topic, payload) => {
  const msg = payload.toString().trim();
  if (topic === T.status) {
    aplicarEstado(msg === "1");
  } else if (topic === T.evento) {
    addEvento(msg);
    toast(msg, "ok");
  }
});

// ---------- Botões ----------
function enviar(cmd, botao) {
  if (!client.connected) { toast("Sem conexão: comando não enviado", "erro"); return; }
  botao.disabled = true;
  client.publish(T.cmd, cmd, { qos: 1 }, (err) => {
    if (err) { botao.disabled = false; toast("Falha ao enviar comando", "erro"); }
    else toast(`Comando enviado: ${cmd}`);
  });
  // se o ESP32 não responder (ex.: já estava nesse estado), libera o botão
  setTimeout(() => { botao.disabled = false; }, 3000);
}

$("btn-abrir").addEventListener("click", (e) => enviar("ABRIR", e.currentTarget));
$("btn-fechar").addEventListener("click", (e) => enviar("FECHAR", e.currentTarget));
