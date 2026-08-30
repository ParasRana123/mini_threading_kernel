/**
 * Microkernel Threading Runtime - Dashboard Application Logic
 * Manages simulation playback, live C binary streaming, Gantt charts,
 * TCB inspector, and intrusive FIFO queue visualization.
 */

// Application State
const state = {
    scenario: "cooperative",
    quantum: 4,
    speed: 1.0,
    frames: [],
    frameIndex: 0,
    isPlaying: false,
    timer: null,
    customThreads: [],
    eventSource: null
};

// DOM Elements
const el = {
    // Top Stats
    kernelStatusBadge: document.getElementById("kernelStatusBadge"),
    navContextSwitches: document.getElementById("navContextSwitches"),
    navActiveThreads: document.getElementById("navActiveThreads"),
    navCurrentTick: document.getElementById("navCurrentTick"),

    // Controls
    scenarioSelect: document.getElementById("scenarioSelect"),
    btnPlayPause: document.getElementById("btnPlayPause"),
    playIcon: document.getElementById("playIcon"),
    playText: document.getElementById("playText"),
    btnStepBack: document.getElementById("btnStepBack"),
    btnStepForward: document.getElementById("btnStepForward"),
    btnReset: document.getElementById("btnReset"),
    speedSlider: document.getElementById("speedSlider"),
    speedVal: document.getElementById("speedVal"),
    quantumSlider: document.getElementById("quantumSlider"),
    quantumVal: document.getElementById("quantumVal"),
    btnRunBinary: document.getElementById("btnRunBinary"),
    btnOpenCustomModal: document.getElementById("btnOpenCustomModal"),

    // CPU & Contexts
    cpuStateBadge: document.getElementById("cpuStateBadge"),
    cpuCoreVisual: document.getElementById("cpuCoreVisual"),
    cpuThreadName: document.getElementById("cpuThreadName"),
    cpuThreadTid: document.getElementById("cpuThreadTid"),
    quantumRemainingText: document.getElementById("quantumRemainingText"),
    quantumBarFill: document.getElementById("quantumBarFill"),
    cardMainCtx: document.getElementById("cardMainCtx"),
    cardSchedCtx: document.getElementById("cardSchedCtx"),
    mainCtxStatus: document.getElementById("mainCtxStatus"),
    schedCtxStatus: document.getElementById("schedCtxStatus"),

    // Ready Queue
    readyQueueList: document.getElementById("readyQueueList"),
    readyQueueCount: document.getElementById("readyQueueCount"),

    // Sync Primitives
    mutexStatus: document.getElementById("mutexStatus"),
    mutexOwner: document.getElementById("mutexOwner"),
    mutexWaitersList: document.getElementById("mutexWaitersList"),
    condNotFullWaiters: document.getElementById("condNotFullWaiters"),
    condNotEmptyWaiters: document.getElementById("condNotEmptyWaiters"),
    semValueBadge: document.getElementById("semValueBadge"),
    semWaitersList: document.getElementById("semWaitersList"),

    // Timeline & TCBs
    timelineTracks: document.getElementById("timelineTracks"),
    tcbCardsList: document.getElementById("tcbCardsList"),
    tcbCountBadge: document.getElementById("tcbCountBadge"),

    // Logs & Terminal
    tabEventsBtn: document.getElementById("tabEventsBtn"),
    tabTerminalBtn: document.getElementById("tabTerminalBtn"),
    paneEvents: document.getElementById("paneEvents"),
    paneTerminal: document.getElementById("paneTerminal"),
    eventLogStream: document.getElementById("eventLogStream"),
    terminalOutput: document.getElementById("terminalOutput"),
    btnClearLogs: document.getElementById("btnClearLogs"),

    // Modal
    customThreadModal: document.getElementById("customThreadModal"),
    btnCloseModal: document.getElementById("btnCloseModal"),
    btnCancelModal: document.getElementById("btnCancelModal"),
    btnAddThreadSubmit: document.getElementById("btnAddThreadSubmit"),
    modalThreadName: document.getElementById("modalThreadName"),
    modalBurst: document.getElementById("modalBurst"),
    modalYields: document.getElementById("modalYields")
};

// Binary map for scenarios
const scenarioBinaryMap = {
    "cooperative": "ex1_basic",
    "producer_consumer": "ex2_producer_consumer",
    "preemption": "ex3_preemption",
    "join": "ex4_join"
};

// Initialize Application
async function initApp() {
    setupEventListeners();
    await loadSimulation();
}

function setupEventListeners() {
    // Scenario change
    el.scenarioSelect.addEventListener("change", async (e) => {
        state.scenario = e.target.value;
        pauseSimulation();
        if (state.scenario === "custom") {
            el.btnOpenCustomModal.style.display = "inline-flex";
            if (state.customThreads.length === 0) {
                state.customThreads = [
                    { name: "Worker Alpha", burst: 3, yield_count: 2 },
                    { name: "Worker Beta", burst: 2, yield_count: 3 }
                ];
            }
        } else {
            el.btnOpenCustomModal.style.display = "none";
        }
        await loadSimulation();
    });

    // Playback buttons
    el.btnPlayPause.addEventListener("click", togglePlayPause);
    el.btnStepForward.addEventListener("click", () => {
        pauseSimulation();
        stepForward();
    });
    el.btnStepBack.addEventListener("click", () => {
        pauseSimulation();
        stepBackward();
    });
    el.btnReset.addEventListener("click", () => {
        pauseSimulation();
        state.frameIndex = 0;
        renderCurrentFrame();
    });

    // Sliders
    el.speedSlider.addEventListener("input", (e) => {
        state.speed = parseFloat(e.target.value);
        el.speedVal.textContent = `${state.speed.toFixed(2)}x`;
        if (state.isPlaying) {
            pauseSimulation();
            playSimulation();
        }
    });

    el.quantumSlider.addEventListener("input", async (e) => {
        state.quantum = parseInt(e.target.value, 10);
        el.quantumVal.textContent = `${state.quantum} ticks`;
        pauseSimulation();
        await loadSimulation();
    });

    // Run C Binary
    el.btnRunBinary.addEventListener("click", runLiveBinary);

    // Tabs
    el.tabEventsBtn.addEventListener("click", () => {
        el.tabEventsBtn.classList.add("active");
        el.tabTerminalBtn.classList.remove("active");
        el.paneEvents.classList.add("active");
        el.paneTerminal.classList.remove("active");
    });

    el.tabTerminalBtn.addEventListener("click", () => {
        el.tabTerminalBtn.classList.add("active");
        el.tabEventsBtn.classList.remove("active");
        el.paneTerminal.classList.add("active");
        el.paneEvents.classList.remove("active");
    });

    el.btnClearLogs.addEventListener("click", () => {
        el.eventLogStream.innerHTML = "";
        el.terminalOutput.innerHTML = "";
    });

    // Modal
    el.btnOpenCustomModal.addEventListener("click", () => {
        el.customThreadModal.style.display = "flex";
    });

    const closeModal = () => {
        el.customThreadModal.style.display = "none";
    };
    el.btnCloseModal.addEventListener("click", closeModal);
    el.btnCancelModal.addEventListener("click", closeModal);

    el.btnAddThreadSubmit.addEventListener("click", async () => {
        const name = el.modalThreadName.value.trim() || `Thread ${state.customThreads.length + 1}`;
        const burst = parseInt(el.modalBurst.value, 10) || 3;
        const yield_count = parseInt(el.modalYields.value, 10) || 2;
        state.customThreads.push({ name, burst, yield_count });
        closeModal();
        await loadSimulation();
    });
}

// Fetch simulation data from backend
async function loadSimulation() {
    try {
        const response = await fetch("/api/simulate", {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify({
                scenario: state.scenario,
                quantum: state.quantum,
                custom_threads: state.customThreads
            })
        });

        const data = await response.json();
        if (data.status === "success") {
            state.frames = data.frames || [];
            state.frameIndex = 0;
            renderCurrentFrame();
        }
    } catch (err) {
        console.error("Error loading simulation:", err);
    }
}

// Playback Logic
function togglePlayPause() {
    if (state.isPlaying) {
        pauseSimulation();
    } else {
        playSimulation();
    }
}

function playSimulation() {
    if (state.frameIndex >= state.frames.length - 1) {
        state.frameIndex = 0;
    }
    state.isPlaying = true;
    el.playIcon.textContent = "⏸";
    el.playText.textContent = "Pause";
    el.kernelStatusBadge.textContent = "RUNNING";
    el.kernelStatusBadge.className = "stat-value status-running";

    const intervalMs = Math.max(80, Math.floor(400 / state.speed));
    state.timer = setInterval(() => {
        if (state.frameIndex < state.frames.length - 1) {
            state.frameIndex++;
            renderCurrentFrame();
        } else {
            pauseSimulation();
        }
    }, intervalMs);
}

function pauseSimulation() {
    state.isPlaying = false;
    if (state.timer) {
        clearInterval(state.timer);
        state.timer = null;
    }
    el.playIcon.textContent = "▶";
    el.playText.textContent = "Play";
    el.kernelStatusBadge.textContent = "PAUSED";
    el.kernelStatusBadge.className = "stat-value status-idle";
}

function stepForward() {
    if (state.frameIndex < state.frames.length - 1) {
        state.frameIndex++;
        renderCurrentFrame();
    }
}

function stepBackward() {
    if (state.frameIndex > 0) {
        state.frameIndex--;
        renderCurrentFrame();
    }
}

// Render Snapshot Frame
function renderCurrentFrame() {
    if (!state.frames.length || state.frameIndex >= state.frames.length) return;
    const f = state.frames[state.frameIndex];

    // 1. Top Navbar Stats
    el.navContextSwitches.textContent = f.context_switches;
    const activeCount = Object.values(f.threads).filter(t => t.state === "TS_READY" || t.state === "TS_RUNNING" || t.state === "TS_BLOCKED").length;
    el.navActiveThreads.textContent = activeCount;
    el.navCurrentTick.textContent = f.tick;

    // 2. CPU Core Panel
    const curThread = f.current_tid ? f.threads[f.current_tid] : null;
    if (curThread && curThread.state === "TS_RUNNING") {
        el.cpuStateBadge.textContent = `TS_RUNNING (${curThread.name})`;
        el.cpuStateBadge.style.color = "#10b981";
        el.cpuCoreVisual.classList.add("running");
        el.cpuThreadName.textContent = curThread.name;
        el.cpuThreadTid.textContent = `TID: ${curThread.tid} | Color: ${curThread.color}`;
        el.cpuThreadName.style.color = curThread.color;

        const qLeft = Math.max(0, f.current_quantum_left);
        el.quantumRemainingText.textContent = `${qLeft} / ${f.quantum} ticks`;
        const pct = Math.max(0, Math.min(100, (qLeft / f.quantum) * 100));
        el.quantumBarFill.style.width = `${pct}%`;
        el.quantumBarFill.style.background = pct < 35 ? "#f43f5e" : "linear-gradient(90deg, #10b981, #38bdf8)";

        el.schedCtxStatus.textContent = "Yielded CPU to Thread context";
        el.schedCtxStatus.style.color = "#94a3b8";
        el.cardSchedCtx.classList.remove("active-ctx");
        el.cardMainCtx.classList.remove("active-ctx");
    } else {
        el.cpuStateBadge.textContent = "CPU IDLE / SCHED_CTX";
        el.cpuStateBadge.style.color = "#818cf8";
        el.cpuCoreVisual.classList.remove("running");
        el.cpuThreadName.textContent = "scheduler_loop()";
        el.cpuThreadName.style.color = "#818cf8";
        el.cpuThreadTid.textContent = "Dedicated Kernel Stack";
        el.quantumRemainingText.textContent = "Waiting for next thread";
        el.quantumBarFill.style.width = "0%";

        el.schedCtxStatus.textContent = "Selecting next runnable TCB from Ready Queue";
        el.schedCtxStatus.style.color = "#818cf8";
        el.cardSchedCtx.classList.add("active-ctx");
    }

    // 3. Ready Queue (FIFO)
    el.readyQueueCount.textContent = `${f.ready_q.length} Threads`;
    if (f.ready_q.length === 0) {
        el.readyQueueList.innerHTML = '<div class="empty-state">No threads in Ready Queue</div>';
    } else {
        el.readyQueueList.innerHTML = f.ready_q.map(tid => {
            const t = f.threads[tid];
            if (!t) return "";
            return `
                <div class="queue-item" style="border-left: 3px solid ${t.color};">
                    <span class="queue-pill" style="background: ${t.color};"></span>
                    <span>TID ${t.tid}: ${t.name}</span>
                </div>
            `;
        }).join("");
    }

    // 4. Sync Primitives
    // Mutex
    const m1 = f.mutexes["m1"] || { locked: false, owner: null, waiters: [] };
    if (m1.locked) {
        el.mutexStatus.textContent = "LOCKED";
        el.mutexStatus.className = "sync-status status-locked";
        const ownerT = f.threads[m1.owner];
        el.mutexOwner.textContent = ownerT ? `TID ${ownerT.tid} (${ownerT.name})` : `TID ${m1.owner}`;
        el.mutexOwner.style.color = ownerT ? ownerT.color : "#f43f5e";
    } else {
        el.mutexStatus.textContent = "UNLOCKED";
        el.mutexStatus.className = "sync-status status-unlocked";
        el.mutexOwner.textContent = "None";
        el.mutexOwner.style.color = "#94a3b8";
    }

    if (m1.waiters.length === 0) {
        el.mutexWaitersList.innerHTML = '<span class="text-muted">Empty</span>';
    } else {
        el.mutexWaitersList.innerHTML = m1.waiters.map(w => `<span class="waiter-tag">TID ${w}</span>`).join("");
    }

    // Condvars
    const cNotFull = f.condvars["c_not_full"] || { waiters: [] };
    el.condNotFullWaiters.innerHTML = cNotFull.waiters.length === 0 ?
        '<span class="text-muted">Empty</span>' :
        cNotFull.waiters.map(w => `<span class="waiter-tag">TID ${w}</span>`).join("");

    const cNotEmpty = f.condvars["c_not_empty"] || { waiters: [] };
    el.condNotEmptyWaiters.innerHTML = cNotEmpty.waiters.length === 0 ?
        '<span class="text-muted">Empty</span>' :
        cNotEmpty.waiters.map(w => `<span class="waiter-tag">TID ${w}</span>`).join("");

    // Semaphore
    const sem1 = f.semaphores["sem1"] || { value: 1, waiters: [] };
    el.semValueBadge.textContent = `Value: ${sem1.value}`;
    el.semWaitersList.innerHTML = sem1.waiters.length === 0 ?
        '<span class="text-muted">Empty</span>' :
        sem1.waiters.map(w => `<span class="waiter-tag">TID ${w}</span>`).join("");

    // 5. TCB Cards List
    const threadList = Object.values(f.threads);
    el.tcbCountBadge.textContent = `${threadList.length} TCBs`;
    el.tcbCardsList.innerHTML = threadList.map(t => {
        const isCur = t.tid === f.current_tid;
        const stackPct = Math.min(100, Math.round((t.stack_used / t.stack_size) * 100));
        return `
            <div class="tcb-card ${isCur ? 'active' : ''}" style="border-left-color: ${t.color};">
                <div class="tcb-card-header">
                    <div class="tcb-identity">
                        <span class="tcb-tid-badge" style="color: ${t.color};">TID ${t.tid}</span>
                        <span class="tcb-name">${t.name}</span>
                    </div>
                    <span class="state-badge state-${t.state}">${t.state}</span>
                </div>
                <div class="tcb-details-row">
                    <span>CPU Time: <strong>${t.cpu_time} ticks</strong></span>
                    <span>Retval: <strong>${t.retval !== null ? t.retval : '--'}</strong></span>
                </div>
                <div class="tcb-details-row">
                    <span>Stack: ${(t.stack_used / 1024).toFixed(1)}KB / ${(t.stack_size / 1024).toFixed(0)}KB</span>
                    <span>Joiner: ${t.joiner ? `TID ${t.joiner}` : 'None'}</span>
                </div>
                <div class="tcb-stack-bar-bg">
                    <div class="tcb-stack-bar-fill" style="width: ${stackPct}%; background: ${t.color};"></div>
                </div>
            </div>
        `;
    }).join("");

    // 6. Gantt Timeline
    const slots = f.timeline.slice(-30);
    el.timelineTracks.innerHTML = slots.map((s, idx) => {
        const isCurrent = idx === slots.length - 1;
        return `
            <div class="timeline-slot ${isCurrent ? 'current' : ''}" style="background: ${s.color};" title="Tick ${s.tick}: ${s.name} (${s.state})">
                <span>T${s.tid}</span>
            </div>
        `;
    }).join("");

    // 7. Event Stream
    if (f.logs && f.logs.length > 0) {
        el.eventLogStream.innerHTML = f.logs.map(log => {
            let cls = "log-info";
            if (log.level === "SCHED") cls = "log-sched";
            else if (log.level === "SYNC") cls = "log-sync";
            else if (log.level === "PREEMPT") cls = "log-preempt";
            else if (log.level === "SUCCESS") cls = "log-success";

            return `<div class="log-entry ${cls}">[Tick ${String(log.tick).padStart(2, '0')}] ${log.msg}</div>`;
        }).join("");
        el.eventLogStream.scrollTop = el.eventLogStream.scrollHeight;
    }
}

// Live C Binary Runner
function runLiveBinary() {
    const binary = scenarioBinaryMap[state.scenario] || "ex1_basic";

    // Switch to terminal tab
    el.tabTerminalBtn.click();

    el.terminalOutput.innerHTML = `
        <div class="terminal-line text-cyan">$ ./ ${binary}</div>
        <div class="terminal-line text-muted">Spawning POSIX ucontext N:1 Linux runtime in WSL...</div>
    `;

    if (state.eventSource) {
        state.eventSource.close();
    }

    const sse = new EventSource(`/api/stream-binary?binary=${encodeURIComponent(binary)}`);
    state.eventSource = sse;

    sse.onmessage = (e) => {
        try {
            const data = JSON.parse(e.data);
            if (data.type === "log") {
                const line = document.createElement("div");
                line.className = "terminal-line";
                line.textContent = data.text;
                el.terminalOutput.appendChild(line);
                el.terminalOutput.scrollTop = el.terminalOutput.scrollHeight;
            } else if (data.type === "start" || data.type === "end") {
                const line = document.createElement("div");
                line.className = "terminal-line text-cyan";
                line.textContent = `[Kernel Status] ${data.msg}`;
                el.terminalOutput.appendChild(line);
                el.terminalOutput.scrollTop = el.terminalOutput.scrollHeight;
                if (data.type === "end") {
                    sse.close();
                }
            }
        } catch (err) {
            console.error("SSE parse error:", err);
        }
    };

    sse.onerror = () => {
        const line = document.createElement("div");
        line.className = "terminal-line text-muted";
        line.textContent = "[Connection closed]";
        el.terminalOutput.appendChild(line);
        sse.close();
    };
}

// Start application
document.addEventListener("DOMContentLoaded", initApp);
