/* Sample HA state only. Mock services never publish MQTT or reach a Cube. */
export function fixture({autoAck = false} = {}) {
  const registry = [], states = {}, calls = [];
  const info = {
    max_radio_address_source: "Cube DataFlash", firmware: "maxcube2ha-mqtt-11", build: "Preview data",
    mac_address: "00:00:00:00:00:01", ip_address: "192.0.2.10", mqtt_broker: "192.0.2.5:1883",
    max_radio_address: "1810B9", serial_number: "NKF0015744", identity_valid: true, identity_conflict: false,
    identity_scan_pending: false, identity_record_offset: 32480, clock_synchronized: true,
    known_devices: 3, online_devices: 2, low_battery_devices: 1, battery_unknown_devices: 1,
    radio_queue: 0, radio_queue_capacity: 8, radio_credit_checks: "disabled", rx_frames: 482,
    mqtt_persistent_acks: 17, mqtt_puback_timeouts: 0, mqtt_disconnects: 1, mqtt_connection_attempts: 2,
    mqtt_authentication_failures: 0, mqtt_protocol_errors: 0, mqtt_reconnect_delay_seconds: 0,
    hide_week_profiles: true, hide_advanced_settings: true, hide_device_settings: true,
    uptime: 18243, mqtt_settings_source: "Cube DataFlash", mqtt_tls: false,
  };
  const add = (uid, entity, device, state = "unknown", attributes = {}) => {
    registry.push({ entity_id: entity, unique_id: uid, platform: "mqtt", device_id: device, disabled_by: null });
    states[entity] = { entity_id: entity, state, attributes, last_updated: new Date().toISOString() };
    return entity;
  };
  add("max_bridge_uptime", "sensor.cube_metrics_renamed", "cube", "18243", info);
  add("max_bridge_hide_advanced_settings", "switch.legacy_network", "cube", "on");
  add("max_bridge_hide_device_settings", "switch.new_advanced", "cube", "on");
  add("max_bridge_hide_week_profiles", "switch.schedule", "cube", "on");
  add("max_bridge_filter", "switch.admission_filter", "cube", "off");
  add("max_bridge_pair", "button.pair", "cube");
  const attributes = {
    group_id: 1, group_source: "radio_header", command_status: "idle", command_sequence: 0, command: "", week_profile_status: {}, serial_number: null,
    partners: [{ address: "088052", name: "Living room wall", configured: true, observed: true, type: 3 },
      { address: "08804E", name: "Window", same_group: true }], same_group_count: 2,
  };
  for (const [address, id, state, battery] of [["08289D", "rad", "heat", "on"], ["088052", "wall", "auto", "unknown"], ["08804E", "window", "unavailable", "unavailable"]]) {
    const a = { ...attributes, group_id: id === "window" ? null : 1, group_source: id === "window" ? "unknown" : "radio_header", temperature: 21, current_temperature: 20.3, hvac_modes: ["auto","heat","off"], preset_modes: ["none","eco","comfort","boost"], device_type: id === "rad" ? 1 : id === "wall" ? 3 : 4, age_seconds: 35 };
    add(`max_${address}_${id === "window" ? "window" : "climate"}`, `${id === "window" ? "binary_sensor" : "climate"}.renamed_${id}`, id, state, a);
    if (id === "rad") add(`max_${address}_valve_position`, `sensor.valve_${id}`, id, "39");
    add(`max_${address}_rssi`, `sensor.rssi_${id}`, id, id === "rad" ? "-61" : "unknown");
    add(`max_${address}_battery`, `binary_sensor.battery_${id}`, id, battery);
    add(`max_${address}_room`, `text.room_${id}`, id, id === 'rad' ? 'Office' : 'Living room');
    add(`max_${address}_last_seen`, `sensor.last_seen_${id}`, id, "2026-11-27T18:00:00Z", a);
    for (const key of ["forget", "factory_reset", "remove_group", "time"]) add(`max_${address}_${key}`, `button.${id}_${key}`, id);
    for (const key of ["link", "unlink", "config_temperatures", "config_valve", "vacation", "week_profile_monday"]) add(`max_${address}_${key}`, `text.${id}_${key}`, id, "");
    if (id !== "window") {
      states[`text.${id}_week_profile_monday`].state = '17,06:00,21,22:00,17';
      for (const day of ['tuesday','wednesday','thursday','friday','saturday','sunday']) add(`max_${address}_week_profile_${day}`, `text.${id}_week_profile_${day}`, id, 'unknown');
    }
    for (const key of ["group_id", "eco_temp", "comfort_temp", "boost_valve_position", "measurement_offset"]) add(`max_${address}_${key}`, `number.${id}_${key}`, id, key === "group_id" ? "1" : "20");
    add(`max_${address}_display_mode`, `select.${id}_display_mode`, id, "Actual");
  }
  const devices = {
    cube: { name: "MAX! Cube", name_by_user: "Home heating" },
    rad: { name: "Bureau radiator", area_id: "office" }, wall: { name: "Living room wall", area_id: "living" }, window: { name: "Window contact", area_id: "living" },
  };
  let notify = () => {};
  const hass = {
    connected: true, states, devices, areas: {office:{name:"Office"},living:{name:"Living room"}}, user:{id:"preview",is_admin:true},
    connection: { subscribeEvents: async () => () => {} },
    callWS: async ({type}) => type === "config/device_registry/list" ? Object.entries(devices).map(([id,d])=>({id,...d})) : type === "config/area_registry/list" ? [{area_id:"office",name:"Office"},{area_id:"living",name:"Living room"}] : registry,
    callService: async (domain, service, data) => {
      calls.push({ domain, service, data: { ...data } });
      if (domain === "switch") {
        const state = service === "turn_on" ? "on" : "off";
        hass.states = { ...hass.states, [data.entity_id]: { ...hass.states[data.entity_id], state } };
      }
      if (autoAck && domain === 'text' && data.entity_id.includes('_week_profile_')) {
        const entry = registry.find(e => e.entity_id === data.entity_id);
        const day = entry.unique_id.split('_week_profile_')[1];
        const address = entry.unique_id.slice(4,10), sequence = Number(hass.states[`climate.renamed_${entry.device_id}`].attributes.command_sequence)+1;
        const report = (status) => {
          const updated = {...hass.states};
          for (const e of registry.filter(e => e.unique_id.startsWith(`max_${address}_`))) {
            const s = updated[e.entity_id];
            if (s?.attributes && Object.hasOwn(s.attributes,'group_id')) updated[e.entity_id] = {...s,attributes:{...s.attributes,command:'week_profile',command_sequence:sequence,command_status:status,week_profile_status:{[day]:status}}};
          }
          if (status === 'acknowledged') updated[data.entity_id] = {...updated[data.entity_id],state:data.value};
          hass.states=updated;notify();
        };
        setTimeout(()=>report('pending'),100);setTimeout(()=>report('sent'),600);setTimeout(()=>report('acknowledged'),1400);
      }
      notify();
    },
  };
  return { registry, hass, calls, info, notify: (fn) => { notify = fn; } };
}

export function installNativePreview() {
  window.loadCardHelpers = async () => ({ createCardElement: (config) => {
    const element = document.createElement("div");
    element.className = "mock-native";
    element.style.cssText = "border:1px solid var(--divider-color);padding:14px;border-radius:12px;margin:12px 0";
    Object.defineProperty(element, "hass", { set(hass) {
      element.replaceChildren();
      for (const row of config.entities) {
        const line = document.createElement("div"); line.style.cssText = "display:flex;justify-content:space-between;gap:16px;padding:10px 0";
        const label = document.createElement("span"), value = document.createElement("span");
        label.textContent = row.name; value.textContent = hass.states[row.entity]?.state || "unknown";
        line.append(label, value); element.append(line);
      }
    } });
    element.config = config;
    return element;
  } });
}
