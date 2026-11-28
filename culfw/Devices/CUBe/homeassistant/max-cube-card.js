/* MAX! Cube dashboard. No dependencies, tokens, or direct MQTT connections. */
import "./max-schedule-editor.js?v=2";
import "./max-device-panel.js?v=4";
export const CARD_VERSION = "1.3.0";
const UNKNOWN = new Set(["unknown", "unavailable", "", undefined, null]);
const ROOT = "max_bridge_";
const esc = (v) => String(v ?? "").replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[c]);
export const number = (v) => v === null || v === undefined || v === "" || !Number.isFinite(Number(v)) ? null : Number(v);
const count = (v) => number(v) === null ? "Unknown" : String(number(v));
const live = (s) => !!s && !UNKNOWN.has(s.state);
const human = (key) => key.replaceAll("_", " ").replace(/\b\w/g, (c) => c.toUpperCase());

export function buildModel(hass, registry, config = {}) {
  const roots = registry.filter((e) => e.platform === "mqtt" && e.unique_id?.startsWith(ROOT));
  const selected = config.cube_entity && roots.find((e) => e.entity_id === config.cube_entity);
  const deviceIds = [...new Set(roots.map((e) => e.device_id).filter(Boolean))];
  if (config.cube_entity && !selected) return { error: "The configured Cube entity was not found in the MQTT registry." };
  if (!selected && deviceIds.length > 1) return { error: "Choose this Cube with cube_entity in the card configuration." };
  const cubeId = selected?.device_id || deviceIds[0];
  if (!cubeId) return { error: "No MAX! Cube found. Check MQTT discovery and the Cube connection." };
  const cubeEntries = roots.filter((e) => e.device_id === cubeId);
  const rootEntities = Object.fromEntries(cubeEntries.map((e) => [e.unique_id.slice(ROOT.length), e]));
  const anchor = cubeEntries.map((e) => hass.states[e.entity_id]).find((s) => s?.attributes?.max_radio_address_source === "Cube DataFlash");
  const info = anchor?.attributes || {};
  const age = anchor?.last_updated ? (Date.now() - Date.parse(anchor.last_updated)) / 1000 : Infinity;
  const connected = hass.connected !== false && live(anchor) && age < 100;
  const grouped = new Map();
  for (const entry of registry) {
    const match = entry.platform === "mqtt" && /^max_([0-9a-f]{6})_(.+)$/i.exec(entry.unique_id || "");
    if (!match) continue;
    const address = match[1].toUpperCase();
    if (!grouped.has(address)) grouped.set(address, { address, entities: Object.create(null) });
    grouped.get(address).entities[match[2]] = entry;
  }
  const devices = [...grouped.values()].map((d) => {
    const entries = Object.values(d.entities);
    const id = entries.find((e) => e.device_id)?.device_id;
    const device = hass.devices?.[id];
    const main = d.entities.climate || d.entities.window || d.entities.button;
    const state = main && hass.states[main.entity_id];
    const attributes = entries.map((e) => hass.states[e.entity_id]?.attributes).find((a) => a && Object.hasOwn(a, "group_id")) || {};
    const battery = d.entities.battery && hass.states[d.entities.battery.entity_id];
    const roomState = d.entities.room && hass.states[d.entities.room.entity_id];
    const roomName = live(roomState) ? roomState.state : "";
    const haArea = main?.area_id || device?.area_id || entries.find(e => e.area_id)?.area_id;
    const areaId = haArea || (roomName ? "mqtt-room:" + roomName : undefined);
    const areaName = haArea ? hass.areas?.[haArea]?.name : roomName;
    return { ...d, id, main, attributes, battery, areaId, areaName, roomName,
      name: device?.name_by_user || device?.name || `MAX! ${d.address}`,
      status: !connected ? "Cube unavailable" : !state || state.state === "unknown" ? "Unknown" : state.state === "unavailable" ? "Offline" : "Online",
      state,
      present: entries.some((e) => hass.states[e.entity_id]),
    };
  }).filter((d) => d.present).sort((a, b) => a.name.localeCompare(b.name));
  return { info, connected, anchor, rootEntities, devices, cubeId,
    name: hass.devices?.[cubeId]?.name_by_user || hass.devices?.[cubeId]?.name || "MAX! Cube" };
}

export function destructiveAction(model, address, action, partnerAddress) {
  const d = model.devices.find((item) => item.address === address);
  if (!d) throw Error("Select a known device first.");
  const actions = {
    forget: ["forget", "button", "press", "Forget device", "Remove this device from the gateway and Home Assistant. Its physical settings stay intact. It can be discovered again if the admission filter allows it."],
    reset: ["factory_reset", "button", "press", "Factory reset", "Erase the physical device configuration. It may need pairing and configuration again. This does not forget its Home Assistant entry."],
    group: ["remove_group", "button", "press", "Remove radio group", "Clear the physical device's radio group. Existing direct link partners are separate."],
    unlink: ["unlink", "text", "set_value", "Remove link partner", "Remove the link from this device to the selected partner. A reciprocal link on the other device is separate."],
  };
  const spec = actions[action];
  if (!spec) throw Error("Unsupported maintenance action.");
  const entity = d.entities[spec[0]];
  if (!entity || entity.disabled_by || !entity.entity_id.startsWith(spec[1] + ".")) throw Error("This control is hidden or disabled. Turn Hide Network Settings OFF and enable its entity if needed.");
  const data = { entity_id: entity.entity_id };
  let partner;
  if (action === "unlink") {
    partner = (Array.isArray(d.attributes.partners) ? d.attributes.partners : []).find((p) => p.address === partnerAddress && (p.observed || p.configured || p.requested));
    if (!partner) throw Error("Select an observed or configured link; sharing a group alone is not a link.");
    data.value = partner.address + (partner.type >= 1 && partner.type <= 5 ? `:${partner.type}` : "");
  }
  return { address, name: d.name, action, domain: spec[1], service: spec[2], data,
    title: `${spec[3]}: ${d.name}?`, description: spec[4], partner: partner?.address };
}

const STYLE = `
  :host{display:block;container-type:inline-size;color:var(--primary-text-color,#e5edf5);font-family:var(--paper-font-body1_-_font-family,system-ui)}
  *{box-sizing:border-box}ha-card{display:block;border-radius:var(--ha-card-border-radius,20px);background:var(--ha-card-background,var(--card-background-color,#17212d));overflow:hidden}
  .wrap{padding:24px}.top{display:flex;justify-content:space-between;gap:16px;align-items:flex-start}.eyebrow{font-size:11px;font-weight:750;letter-spacing:.13em;text-transform:uppercase;color:var(--secondary-text-color,#9aaabc)}
  h1{font-size:26px;letter-spacing:-.035em;margin:5px 0 8px}h2{font-size:16px;margin:0 0 12px}h3{font-size:14px;margin:0 0 8px}p{line-height:1.55}.muted,.hint{color:var(--secondary-text-color,#9aaabc);font-size:13px}.hint{margin:10px 0 0}
  .badge{border-radius:24px;padding:7px 11px;font-size:12px;white-space:nowrap;background:color-mix(in srgb,var(--primary-color,#40a9c9) 13%,transparent)}.ok{color:var(--success-color,#52bd98)}.warn{color:var(--warning-color,#eeae57)}.bad{color:var(--error-color,#ee7777)}
  .metrics{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:12px;margin:20px 0}.metric,.panel{border:1px solid var(--divider-color,#344251);border-radius:14px;padding:16px;background:var(--secondary-background-color,#1a2734)}.metric .value{font-size:28px;font-weight:650;letter-spacing:-.04em;line-height:1.3;margin:5px 0}.label{font-size:12px;color:var(--secondary-text-color,#9aaabc)}
  .grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:12px}.row{display:flex;justify-content:space-between;align-items:center;gap:16px;padding:11px 0;border-bottom:1px solid var(--divider-color,#344251)}.row:last-child{border:0}.row>span:last-child{text-align:right;overflow-wrap:anywhere}.name{font-weight:600;font-size:14px}.sub{font-size:12px;color:var(--secondary-text-color,#9aaabc);margin-top:4px}.notice{padding:12px 14px;border-radius:10px;border-left:3px solid var(--warning-color,#eeae57);background:color-mix(in srgb,var(--warning-color,#eeae57) 9%,transparent);font-size:13px;margin:15px 0}
  button,select{font:inherit;color:inherit}button{cursor:pointer;border:1px solid var(--divider-color,#344251);border-radius:10px;padding:10px 13px;background:transparent;text-align:left}button:hover{background:color-mix(in srgb,var(--primary-color,#40a9c9) 10%,transparent)}button:focus-visible,select:focus-visible,summary:focus-visible{outline:2px solid var(--primary-color,#40a9c9);outline-offset:3px}button:disabled{cursor:not-allowed;opacity:.45}.primary{background:var(--primary-color,#1686a5);color:var(--text-primary-color,#fff)}.danger{color:var(--error-color,#ee7777);border-color:color-mix(in srgb,var(--error-color,#ee7777) 50%,transparent)}.link{padding:0;border:0;background:none;color:var(--primary-color,#40a9c9)}.actions{display:flex;flex-wrap:wrap;gap:10px;margin-top:14px}
  select{display:block;width:100%;padding:12px;border:1px solid var(--divider-color,#344251);border-radius:10px;background:var(--card-background-color,#17212d);margin:9px 0 15px}label{font-size:13px}input[type=checkbox]{width:20px;height:20px;accent-color:var(--primary-color,#40a9c9)}summary{cursor:pointer;padding:16px 0;font-size:15px;font-weight:600}details{border-top:1px solid var(--divider-color,#344251);margin-top:16px}.native{margin-top:12px}.empty{padding:20px 0;color:var(--secondary-text-color,#9aaabc)}.toast{padding:12px;border-radius:10px;margin:12px 0;background:var(--secondary-background-color,#1a2734);font-size:13px}.tools{display:flex;gap:8px;align-items:center}
  dialog{color:var(--primary-text-color,#e5edf5);background:var(--card-background-color,#17212d);border:1px solid var(--divider-color,#344251);border-radius:18px;padding:24px;max-width:min(480px,calc(100vw - 32px))}dialog::backdrop{background:#0009}dialog h2{font-size:20px}dialog .actions{justify-content:flex-end}.address{font-family:var(--code-font-family,monospace)}
  @container(max-width:550px){.wrap{padding:18px}.metrics{grid-template-columns:repeat(2,minmax(0,1fr))}.metrics .metric:last-child{grid-column:1/-1}.grid{grid-template-columns:1fr}.metric{padding:13px}h1{font-size:23px}.top{gap:10px}.badge{font-size:11px}.row{gap:10px}}
`;

export class MaxCubeCard extends HTMLElement {
  constructor() {
    super(); this.attachShadow({ mode: "open" }); this._registry = []; this._expanded = new Set(); this._selected = ""; this._subscriptions = [];
    this.shadowRoot.addEventListener("focusout", () => setTimeout(() => this._schedule(), 0));
  }
  setConfig(config) {
    if (!["overview", "devices", "maintenance", "diagnostics"].includes(config.view || "overview")) throw Error("view must be overview, devices, maintenance or diagnostics");
    if (this._config && this._config.view !== (config.view || "overview")) { this._scheduleEditor?.stop(); this._devicePanel?.dispose(); }
    this._config = { ...config, view: config.view || "overview" }; this._schedule();
  }
  set hass(hass) {
    const changed = !this._hass || this._hass.connection !== hass.connection;
    this._hass = hass;
    if (this._scheduleEditor && this._registry.length) {
      const model = this._buildModel();
      if (!model.error) this._scheduleEditor.update(hass, model, this._selected); else this._scheduleEditor.stop();
    }
    if (changed && this.isConnected) this._loadRegistry();
    if (this._devicePanel && this._registry.length) { const model = this._buildModel(); if (!model.error) this._devicePanel.update(hass, model); else this._devicePanel.dispose(); }
    if (this._children) for (const child of this._children) child.hass = hass;
    const signature = this._registry.map((e) => hass.states[e.entity_id]);
    if (changed || signature.some((s, i) => s !== this._stateRefs?.[i]) || signature.length !== this._stateRefs?.length || this._devicesRef !== hass.devices || this._connected !== hass.connected) {
      this._stateRefs = signature; this._devicesRef = hass.devices; this._connected = hass.connected; this._schedule();
    }
  }
  getCardSize() { return this._config?.view === "overview" ? 9 : 7; }
  getGridOptions() { return { columns: "full", rows: "auto", min_columns: 6 }; }
  static getStubConfig() { return { view: "overview" }; }
  connectedCallback() {
    if (this._hass) this._loadRegistry(); this._schedule();
    clearInterval(this._freshnessTimer); this._freshnessTimer = setInterval(() => this._schedule(), 15000);
  }
  disconnectedCallback() {
    this._scheduleEditor?.stop(); this._devicePanel?.dispose();
    this._generation = (this._generation || 0) + 1;
    for (const unsub of this._subscriptions) unsub(); this._subscriptions = []; clearTimeout(this._refreshTimer);
    clearInterval(this._freshnessTimer);
    this._dialog?.close(); this._dialogHost?.remove();
  }
  _schedule() {
    if (this._scheduled) return;
    this._scheduled = true;
    requestAnimationFrame(() => { this._scheduled = false; if (this.isConnected) this._render(); });
  }
  async _loadRegistry() {
    if (!this._hass || this._loading) return;
    this._loading = true; const generation = this._generation || 0; const hass = this._hass;
    try {
      const results = await Promise.allSettled([hass.callWS({ type: "config/entity_registry/list" }), hass.callWS({ type: "config/device_registry/list" }), hass.callWS({ type: "config/area_registry/list" })]);
      if (results[0].status !== "fulfilled") throw results[0].reason;
      const registry = results[0].value;
      if (results[1].status === "fulfilled" && Array.isArray(results[1].value)) this._deviceRegistry = Object.fromEntries(results[1].value.filter(d=>d.id).map(d=>[d.id,d]));
      if (results[2].status === "fulfilled" && Array.isArray(results[2].value)) this._areaRegistry = Object.fromEntries(results[2].value.filter(a=>a.area_id).map(a=>[a.area_id,a]));
      if (!this.isConnected || generation !== (this._generation || 0)) return;
      this._registry = registry.filter((e) => e.platform === "mqtt" && /^max_(?:bridge_|[0-9a-f]{6}_)/i.test(e.unique_id || ""));
      this._error = "";
      if (!this._subscriptions.length && hass.connection?.subscribeEvents) {
        for (const event of ["entity_registry_updated", "device_registry_updated", "area_registry_updated"]) {
          const unsub = await hass.connection.subscribeEvents(() => {
            clearTimeout(this._refreshTimer); this._refreshTimer = setTimeout(() => this._loadRegistry(), 300);
          }, event);
          if (this.isConnected && generation === (this._generation || 0)) this._subscriptions.push(unsub); else unsub();
        }
      }
    } catch (_) { this._error = "Could not read the entity registry. Check your HA connection and account permissions, then refresh."; }
    finally { this._loading = false; this._schedule(); }
  }
  _buildModel() { return buildModel({ ...this._hass, devices: { ...this._deviceRegistry, ...this._hass.devices }, areas: { ...this._areaRegistry, ...this._hass.areas } }, this._registry, this._config); }
  _entryState(entry) { return entry && this._hass.states[entry.entity_id]; }
  _enabled(entry) { const state = this._entryState(entry); return !!entry && !entry.disabled_by && !!state && state.state !== "unavailable"; }
  _more(entry) {
    if (entry) this.dispatchEvent(new CustomEvent("hass-more-info", { detail: { entityId: entry.entity_id }, bubbles: true, composed: true }));
  }
  _metric(label, value, note, tone = "") { return `<div class="metric"><div class="label">${esc(label)}</div><div class="value ${esc(tone)}">${esc(value)}</div><div class="sub">${esc(note)}</div></div>`; }
  _row(label, value, cls = "") { return `<div class="row"><span>${esc(label)}</span><span class="${esc(cls)}">${esc(value ?? "Unknown")}</span></div>`; }
  _overview(m) {
    const a = m.info, known = number(a.known_devices), online = number(a.online_devices);
    const offline = known !== null && online !== null ? Math.max(0, known - online) : null;
    const identity = a.identity_scan_pending === true ? "Scanning" : a.identity_conflict === true ? "Conflict" : a.identity_valid === true ? "Verified" : a.identity_valid === false ? "Invalid" : "Unknown";
    return `${!m.connected ? '<div class="notice">Cube unavailable or telemetry stale. Values below are last reported, not current device health.</div>' : ""}
      <div class="metrics">${this._metric("Known devices", count(known), `${count(online)} online · ${count(offline)} offline`)}
      ${this._metric("Low batteries", count(a.low_battery_devices), `Battery unknown: ${count(a.battery_unknown_devices)}`, number(a.low_battery_devices) > 0 ? "warn" : "")}
      ${this._metric("Radio queue", count(a.radio_queue), `${count(a.radio_queue_capacity)} slots · credits ${a.radio_credit_checks || "unknown"}`)}</div>
      <div class="grid"><div class="panel"><h2>MQTT</h2>${this._row("Availability", m.connected ? "Connected" : "Unavailable", m.connected ? "ok" : "bad")}${this._row("Broker", a.mqtt_broker)}${this._row("Confirmed saves", count(a.mqtt_persistent_acks))}${this._row("PUBACK timeouts since boot", count(a.mqtt_puback_timeouts))}</div>
      <div class="panel"><h2>Cube identity</h2>${this._row("Original identity", identity, identity === "Verified" ? "ok" : identity === "Scanning" ? "" : "warn")}${this._row("MAX! address", a.max_radio_address, "address")}${this._row("Serial number", a.serial_number || "Unknown")}${this._row("Clock", a.clock_synchronized === true ? "Synchronized" : a.clock_synchronized === false ? "Needs synchronization" : "Unknown")}</div></div>
      <p class="hint">Battery counts use received radio flags. Zero low-battery alerts does not mean all batteries are known.</p>
      <details data-section="attention" ${this._expanded.has("attention") ? "open" : ""}><summary>Devices needing attention</summary>${this._deviceList(m, true)}</details>`;
  }
  _deviceList(m, attention = false) {
    const devices = m.devices.filter((d) => !attention || d.status !== "Online" || d.battery?.state === "on");
    if (!devices.length) return '<p class="empty">No reported device alerts.</p>';
    return devices.map((d) => `<div class="row"><div><button class="link name" data-more="${esc(d.main?.entity_id || "")}">${esc(d.name)}</button><div class="sub address">${esc(d.address)} · ${d.attributes.group_id === null || d.attributes.group_id === undefined ? "Group unknown" : `Group ${esc(d.attributes.group_id)}`}</div></div><div><span class="${d.status === "Online" ? "ok" : "warn"}">${esc(d.status)}</span><div class="sub">Battery: ${d.battery?.state === "on" ? "LOW" : d.battery?.state === "off" ? "OK" : "unknown"}</div></div></div>`).join("");
  }
  _toggle(m, key, label, hint) {
    const entry = m.rootEntities[key], state = this._entryState(entry);
    return `<label class="row"><span><span class="name">${esc(label)}</span><div class="sub">${esc(hint)}</div></span><input type="checkbox" data-toggle="${esc(key)}" aria-label="${esc(label)}" ${state?.state === "on" ? "checked" : ""} ${this._enabled(entry) && m.connected ? "" : "disabled"}></label>`;
  }
  _maintenance(m) {
    const d = m.devices.find((v) => v.address === this._selected) || m.devices[0];
    if (d) this._selected = d.address;
    const hidden = (key) => this._entryState(m.rootEntities[key])?.state !== "off";
    const network = !hidden("hide_advanced_settings");
    const links = (Array.isArray(d?.attributes.partners) ? d.attributes.partners : []).filter((p) => p.observed || p.configured || p.requested);
    return `<p class="hint">Display preferences are saved by the Cube. Maintenance actions below never run without a confirmation.</p>
      ${this._toggle(m, "hide_week_profiles", "Hide Schedule", "Hide weekly profiles and vacation controls")}
      ${this._toggle(m, "hide_advanced_settings", "Hide Network Settings", "Hide groups, links, reset and removal controls")}
      ${this._toggle(m, "hide_device_settings", "Hide Advanced Settings", "Hide temperature, valve and clock configuration")}
      <div class="actions"><button data-pair ${m.connected && this._enabled(m.rootEntities.pair) ? "" : "disabled"}>Pair a device · 60 seconds</button></div>
      <div style="margin-top:24px"><label for="device">Device to configure</label><select id="device" aria-label="Device to configure">${m.devices.map((v) => `<option value="${esc(v.address)}" ${v.address === d?.address ? "selected" : ""}>${esc(v.name)} · ${esc(v.address)}</option>`).join("")}</select></div>
      ${!d ? '<p class="empty">No discovered devices yet.</p>' : `
      <p class="hint">Selected: <strong>${esc(d.name)}</strong>. Changes affect this device only. An unavailable device may not respond until it sends a new radio frame.</p>
      <details data-section="settings" ${this._expanded.has("settings") ? "open" : ""}><summary>Advanced device settings</summary>${hidden("hide_device_settings") ? '<p class="hint">Turn Hide Advanced Settings OFF to show these controls.</p>' : '<div class="native" data-native="advanced"></div>'}</details>
      <details data-section="schedule" ${this._expanded.has("schedule") ? "open" : ""}><summary>Schedule and vacation</summary>${hidden("hide_week_profiles") ? '<p class="hint">Turn Hide Schedule OFF to show these controls.</p>' : '<div data-schedule-editor></div><div class="native" data-native="schedule"></div>'}</details>
      <details data-section="network" ${this._expanded.has("network") ? "open" : ""}><summary>Network and device maintenance</summary>${!network ? '<p class="hint">Turn Hide Network Settings OFF to show groups, link partners and maintenance actions.</p>' : `
      ${this._toggle(m, "filter", "Filter Unknown Devices", "Restrict discovery of new radio senders; existing entries remain")}
      ${this._row("Current radio group", d.attributes.group_id)}
      ${this._row("Group learned from", d.attributes.group_source)}
      <label for="group">New radio group (0 removes the group)</label><div class="actions"><input id="group" type="number" min="0" max="255" step="1" aria-label="New radio group" value="${esc(this._groupDraft ?? d.attributes.group_id ?? "")}" style="width:100px;padding:10px;border-radius:10px;border:1px solid var(--divider-color);color:inherit;background:transparent"><button data-group ${this._enabled(d.entities.group_id) && m.connected ? "" : "disabled"}>Apply group…</button></div>
      <div class="native" data-native="network"></div>
      <label for="partner">Link partner to remove</label><select id="partner" aria-label="Link partner to remove"><option value="">Choose an observed or configured partner</option>${links.map((p) => `<option value="${esc(p.address)}">${esc(p.name || p.address)} · ${esc(p.address)}${p.configured ? " · configured" : " · observed"}</option>`).join("")}</select>
      <div class="actions"><button data-danger="unlink" ${this._enabled(d.entities.unlink) && m.connected && links.length ? "" : "disabled"}>Remove selected link…</button>
      <button data-danger="group" ${this._enabled(d.entities.remove_group) && m.connected ? "" : "disabled"}>Remove radio group…</button></div>
      <div class="notice">Factory reset erases the physical device configuration. Forget removes its gateway/HA entry. These are different operations.</div>
      <div class="actions"><button class="danger" data-danger="forget" ${this._enabled(d.entities.forget) && m.connected ? "" : "disabled"}>Forget device…</button><button class="danger" data-danger="reset" ${this._enabled(d.entities.factory_reset) && m.connected ? "" : "disabled"}>Factory reset…</button></div>`}</details>`}`;
  }
  _diagnostics(m) {
    const fields = ["firmware", "build", "uptime", "ip_address", "mac_address", "netmask", "gateway", "dhcp", "tcp_port", "max_radio_address", "serial_number", "identity_record_offset", "identity_valid", "identity_conflict", "identity_scan_pending", "mqtt_broker", "mqtt_settings_source", "mqtt_tls", "mqtt_connection_attempts", "mqtt_disconnects", "mqtt_authentication_failures", "mqtt_protocol_errors", "mqtt_puback_timeouts", "mqtt_persistent_acks", "mqtt_reconnect_delay_seconds", "rx_frames", "radio_queue", "radio_queue_capacity", "radio_credit_seconds", "radio_credit_checks", "clock_synchronized", "utc_offset_minutes", "eu_dst"];
    return `<p class="hint">Transport error counters are historical totals since boot, not a verdict on the current connection. No credentials are displayed.</p>${fields.map((k) => this._row(human(k), typeof m.info[k] === "boolean" ? (m.info[k] ? "Yes" : "No") : m.info[k])).join("")}`;
  }
  _render() {
    if (!this._config || !this._hass) return;
    // Updating telemetry must not replace a native editor with unsaved input.
    // Native child cards still receive fresh hass state through the setter.
    let focused = this.shadowRoot.activeElement;
    while (focused?.shadowRoot?.activeElement) focused = focused.shadowRoot.activeElement;
    if (this._scheduleEditor?.drag) return;
    if (focused?.matches('textarea,input:not([type="checkbox"]):not([type="button"]),[contenteditable="true"],[data-handle]')) return;
    this._model = this._buildModel();
    const m = this._model;
    if (this._scheduleEditor) {
      if (m.error) this._scheduleEditor.stop(); else this._scheduleEditor.update(this._hass, m, this._selected);
    }
    const title = this._config.title || ({ overview: m.name || "MAX! Cube", devices: "Everyday controls", maintenance: "Settings & maintenance", diagnostics: "Detailed diagnostics" })[this._config.view];
    const content = this._error || m.error;
    this.shadowRoot.innerHTML = `<style>${STYLE}</style><ha-card><div class="wrap"><div class="top"><div><div class="eyebrow">MAX! Cube · ${esc(this._config.view)}</div><h1>${esc(title)}</h1></div><div class="tools"><span class="badge ${m.connected ? "ok" : "warn"}">${m.connected ? "Connected" : "Unavailable"}</span><button data-refresh aria-label="Refresh registry">↻</button></div></div>
      ${this._message ? `<div role="status" class="toast">${esc(this._message)}</div>` : ""}
      ${content ? `<p class="empty">${esc(this._loading ? "Loading MAX! entities…" : content)}</p>` : this._config.view === "overview" ? this._overview(m) : this._config.view === "devices" ? '<div data-device-panel></div>' : this._config.view === "maintenance" ? this._maintenance(m) : this._diagnostics(m)}
      </div></ha-card>`;
    this._children = [];
    const deviceSlot = this.shadowRoot.querySelector('[data-device-panel]');
    if (deviceSlot) {
      if (!this._devicePanel) {
        this._devicePanel = document.createElement('max-device-panel');
        this._devicePanel.addEventListener('max-cube-action', e => { e.stopPropagation(); e.detail.confirm ? this._confirm(e.detail.action) : this._perform(e.detail.action); });
      }
      this._devicePanel.update(this._hass, m); deviceSlot.append(this._devicePanel);
    }
    const scheduleSlot = this.shadowRoot.querySelector('[data-schedule-editor]');
    if (scheduleSlot && m.devices.find(d => d.address === this._selected)?.entities.climate) {
      this._scheduleEditor ||= document.createElement('max-schedule-editor');
      this._scheduleEditor.update(this._hass, m, this._selected);
      scheduleSlot.append(this._scheduleEditor);
    } else if (scheduleSlot) scheduleSlot.textContent = 'Weekly schedules are available for thermostats.';
    this.shadowRoot.querySelector("[data-refresh]").addEventListener("click", () => this._loadRegistry());
    this.shadowRoot.querySelectorAll("[data-more]").forEach((b) => b.addEventListener("click", () => this._more({ entity_id: b.dataset.more })));
    this.shadowRoot.querySelectorAll("details").forEach((d) => d.addEventListener("toggle", () => d.open ? this._expanded.add(d.dataset.section) : this._expanded.delete(d.dataset.section)));
    this.shadowRoot.querySelector("#device")?.addEventListener("change", (e) => { this._selected = e.target.value; this._groupDraft = undefined; this._schedule(); });
    this.shadowRoot.querySelector("#group")?.addEventListener("input", (e) => { this._groupDraft = e.target.value; });
    this.shadowRoot.querySelector("[data-group]")?.addEventListener("click", () => {
      const d = m.devices.find((item) => item.address === this._selected);
      const value = this.shadowRoot.querySelector("#group").value;
      if (!/^\d{1,3}$/.test(value) || Number(value) > 255) { this._message = "Enter a whole radio group from 0 to 255."; this._schedule(); return; }
      this._confirm({ address: d.address, title: `Set radio group ${value}: ${d.name}?`, description: Number(value) === 0 ? "Clear the physical device's radio group." : "Change this device's radio group. Other devices are not changed automatically.", domain: "number", service: "set_value", data: { entity_id: d.entities.group_id.entity_id, value: Number(value) } });
    });
    this.shadowRoot.querySelectorAll("[data-toggle]").forEach((input) => input.addEventListener("change", () => {
      const entry = m.rootEntities[input.dataset.toggle];
      this._perform({ domain: "switch", service: input.checked ? "turn_on" : "turn_off", data: { entity_id: entry.entity_id } });
    }));
    this.shadowRoot.querySelector("[data-pair]")?.addEventListener("click", () => this._confirm({ title: "Open pairing for 60 seconds?", description: "Nearby MAX! devices entering pairing mode can be admitted during this window.", domain: "button", service: "press", data: { entity_id: m.rootEntities.pair.entity_id } }));
    this.shadowRoot.querySelectorAll("[data-danger]").forEach((button) => button.addEventListener("click", () => {
      try { this._confirm(destructiveAction(m, this._selected, button.dataset.danger, this.shadowRoot.querySelector("#partner")?.value)); }
      catch (error) { this._message = error.message; this._schedule(); }
    }));
    if (!content) this._mountNative(m);
  }
  async _mountNative(m) {
    const generation = this.shadowRoot.querySelector(".wrap");
    try {
      const helpers = await window.loadCardHelpers();
      if (!this.isConnected || generation !== this.shadowRoot.querySelector(".wrap")) return;
      const selected = m.devices.find((d) => d.address === this._selected);
      const advanced = new Set(["config_temperatures", "eco_temp", "comfort_temp", "measurement_offset", "window_open_temp", "window_open_duration", "min_temp", "max_temp", "config_valve", "boost_duration", "boost_valve_position", "decalc_day", "decalc_hour", "max_valve_setting", "valve_offset", "time", "display_mode"]);
      for (const slot of this.shadowRoot.querySelectorAll("[data-native]")) {
        let entries = [];
        if (slot.dataset.native === "everyday") entries = m.devices.filter((d) => d.main?.entity_id.startsWith("climate.")).map((d) => [d.name, d.main]);
        else entries = Object.entries(selected?.entities || {}).filter(([key]) => slot.dataset.native === "advanced" ? advanced.has(key) : slot.dataset.native === "schedule" ? key === "vacation" || key === "vacation_until" : key === "link");
        const entities = entries.filter(([, e]) => !e.disabled_by && this._hass.states[e.entity_id]).map(([key, e]) => ({ entity: e.entity_id, name: slot.dataset.native === "everyday" ? key : human(key) }));
        if (!entities.length) { slot.textContent = "No enabled controls found yet. Allow discovery to update after changing a hide switch."; continue; }
        const card = helpers.createCardElement({ type: "entities", show_header_toggle: false, entities });
        card.hass = this._hass; this._children.push(card); slot.append(card);
      }
    } catch (_) { if (generation === this.shadowRoot.querySelector(".wrap")) for (const slot of this.shadowRoot.querySelectorAll("[data-native]")) slot.textContent = "Native controls could not load. Open the device's entity page or refresh the dashboard."; }
  }
  _confirm(action) {
    /* Keep the dialog outside the rerendered card, preserving focus and the exact
     * selected target even when HA state updates arrive while it is open. */
    if (this._dialog?.open) return;
    action.uniqueId = this._registry.find((e) => e.entity_id === action.data.entity_id)?.unique_id;
    const dialog = document.createElement("dialog"); this._dialog = dialog;
    let submitted = false;
    dialog.setAttribute("aria-labelledby", "confirmation-title"); dialog.setAttribute("aria-describedby", "confirmation-description");
    dialog.innerHTML = `<h2 id="confirmation-title">${esc(action.title)}</h2><p id="confirmation-description">${esc(action.description)}</p>${action.partner ? `<p>Partner: <strong class="address">${esc(action.partner)}</strong></p>` : ""}<div class="actions"><button data-cancel>Cancel</button><button class="danger" data-confirm>Confirm</button></div>`;
    // A body-level host survives replacement of the card and uses HA theme variables.
    const host = document.createElement("div"); host.attachShadow({ mode: "open" });
    host.shadowRoot.innerHTML = `<style>${STYLE}</style>`; host.shadowRoot.append(dialog); document.body.append(host); this._dialogHost = host;
    dialog.addEventListener("close", () => { host.remove(); if (this._dialog === dialog) this._dialog = null; if (this._dialogHost === host) this._dialogHost = null; });
    dialog.addEventListener("cancel", (event) => { event.preventDefault(); dialog.close(); });
    dialog.addEventListener("keydown", (event) => { if (event.key === "Escape") { event.preventDefault(); event.stopPropagation(); dialog.close(); } });
    dialog.querySelector("[data-cancel]").addEventListener("click", () => dialog.close());
    dialog.querySelector("[data-confirm]").addEventListener("click", () => {
      if (submitted) return;
      submitted = true;
      const model = this._buildModel();
      const entry = this._registry.find((e) => e.entity_id === action.data.entity_id);
      if (model.error || !model.connected || !entry || entry.unique_id !== action.uniqueId || !this._enabled(entry) || (action.address && !model.devices.some((d) => d.address === action.address && Object.values(d.entities).some((e) => e.entity_id === action.data.entity_id)))) {
        dialog.close(); this._message = "The target is no longer available. Nothing was sent."; this._schedule(); return;
      }
      dialog.close(); this._groupDraft = undefined; this._perform(action);
    });
    dialog.showModal(); dialog.querySelector("[data-cancel]").focus();
  }
  async _perform(action) {
    try {
      const model = this._buildModel();
      const entry = this._registry.find((e) => e.entity_id === action.data.entity_id);
      if (model.error || !model.connected || !this._enabled(entry)) { this._message = "The target is unavailable. Nothing was sent."; this._schedule(); return; }
      await this._hass.callService(action.domain, action.service, action.data);
      this._message = "Request submitted. Reported values update after confirmation; check Command Status for radio operations.";
    } catch (_) { this._message = "Home Assistant could not submit the request. Check the connection and entity availability."; }
    if (action.address && this._devicePanel?.selected === action.address) {
      this._devicePanel.message = this._message; this._devicePanel.renderDrawer();
    }
    this._schedule();
  }
}

if (!customElements.get("max-cube-card")) customElements.define("max-cube-card", MaxCubeCard);
window.customCards = window.customCards || [];
if (!window.customCards.some((c) => c.type === "max-cube-card")) window.customCards.push({ type: "max-cube-card", name: "MAX! Cube", description: "Cube overview, everyday controls, diagnostics and confirmed maintenance actions", preview: false });
