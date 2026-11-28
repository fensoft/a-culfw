# MAX! Cube dashboard

A Home Assistant Sections dashboard with one small custom card. It uses the
existing MQTT entities and the signed-in HA session: no additional integration,
broker connection, credentials, external JavaScript dependencies or Cube RAM.
Use firmware v10 or newer for the complete transport and identity diagnostics.

## Install

1. Copy [max-cube-card.js](max-cube-card.js), [max-device-panel.js](max-device-panel.js),
   [max-schedule-editor.js](max-schedule-editor.js) and [LICENSE.eq3_max](LICENSE.eq3_max)
   together into `/config/www/`
   in Home Assistant. Create the `www` directory if necessary.
2. In **Settings → Dashboards → Resources**, add `/local/max-cube-card.js?v=4`
   with resource type **JavaScript module**. Enable Advanced Mode in your HA
   profile if the Resources menu is not visible. Reload the browser.
3. Create a new empty dashboard. Open its **Raw configuration editor** and paste
   [dashboard.yaml](dashboard.yaml), then save.

The card resolves MQTT unique IDs through the entity registry, so there are no
hardcoded entity names to edit. Renaming entities does not break the dashboard.
In particular, the older `hide_advanced_settings` unique ID still controls
**Hide Network Settings**; the card keeps that historical mapping intact.

## Views

- **Overview:** gateway availability, known/online/offline counts, low and unknown
  battery states, radio queue, MQTT status, acknowledged saves, identity and clock.
  Unavailable or stale telemetry is labelled as last reported.
- **Devices:** room-based cards with actual/target temperatures, modes, valve
  opening, low battery and radio warnings, RSSI, and age of the last report.
  Search by name, HA area, serial or address; filter for unavailable devices or
  devices needing attention. Collapse or reorder rooms with **Arrange rooms**;
  these preferences are local to this browser and HA user.
  Open a card for a detail drawer with **Device**, **Schedule**, **Partners** and
  **Settings** tabs. Target adjustments stay local until **Apply target**; mode
  and preset buttons submit their explicit command. Unknown values stay unknown.
  Disabled or removed entities are not recreated.
- **Maintenance:** the three hide switches, pairing, a device selector, and
  collapsed advanced, schedule and network sections. Existing HA number/select/
  text controls are used for configuration, with a visual weekly schedule editor.
- **Diagnostics:** firmware, network, radio, MQTT counters and identity details.
  Error counters are labelled as historical totals since boot.

Network controls follow **Hide Network Settings**. Turn it OFF to show group and
link controls, Forget and Factory Reset. Settings remain hidden by default, and
the card never changes the hide switches automatically.

**Confirmations apply to actions performed on this dashboard.** Factory Reset,
Forget, group changes/removal and unlink actions show the exact target before
sending anything. Cancel and Escape send no command. Availability and entity
identity are checked again on confirmation. Existing HA device pages, scripts,
automations and direct MQTT commands retain their own behavior.

Shared radio groups and observed communication are not proof of a configured
binding. The unlink picker excludes peers inferred only from a shared group;
links are directional and removing one does not remove the reciprocal link.

## Card configuration

```yaml
type: custom:max-cube-card
view: overview # overview, devices, maintenance, diagnostics
```

An optional `title` overrides the heading. If more than one Cube device is found,
set `cube_entity` to an existing diagnostic entity belonging to the chosen Cube.
The current firmware's global bridge/device MQTT identifiers still limit true
multi-Cube isolation; this dashboard does not claim to solve that separately.

When updating the JavaScript resource, change its URL version (for example,
`?v=5`) to refresh browser caches. Keep all three JavaScript files together and
update them as a set. No firmware flash is needed for UI updates.

## Device drawer

Room grouping follows the device/entity area in HA. If no HA area is assigned,
the retained MQTT **Room** text entity supplies the room name instead (firmware
v12+). Set it under the device drawer's **Settings** tab, alongside Device Name.
It stays on the broker across Cube and HA restarts and remains editable for
sleeping devices. A room label never changes radio groups or creates bindings.
Entity icons follow HA customizations.

**Partners** distinguishes configured links, observed communication, unconfirmed
requests and peers inferred only from a shared nonzero group. Group-only peers
cannot be unlinked. Add/remove operations review the exact directional source
and partner; the reverse direction remains separate. The drawer follows
**Hide Network Settings**.

**Settings** replaces raw configuration CSV with labelled temperature and valve
forms, units and per-field help. Unknown fields are empty and must be entered
explicitly. Before sending, a confirmation lists every value in the full block.
The firmware remains responsible for radio acknowledgement and persistence.
The drawer follows **Hide Advanced Settings**. Schedule and vacation controls
follow **Hide Schedule**, using the same visual editor described below.

Configuration, linking and schedule editing in this drawer are shown only to
HA administrators. This is a UI restriction, not a replacement for HA/MQTT
permissions; native entity pages, automations and direct MQTT keep their own
access rules. Everyday thermostat controls remain available to HA users with
access to the dashboard.

## Weekly schedule editor

Turn **Hide Schedule OFF**, select a thermostat in **Maintenance**, then expand
**Schedule and vacation**. The editor shows seven coloured daily timelines.
Select a period to inspect it; enable **Edit schedule** to change it. Drag a
boundary, use its left/right arrow keys, or enter an end time in five-minute
steps. Temperatures use 0.5 °C steps from 4.5 to 30.5 °C. Split or delete periods,
up to the protocol limit of thirteen per day. The final period ends at 24:00.
The current-time marker uses your browser's local clock; schedule times must
match the thermostat's local clock.

Copy a day to selected days, weekdays, weekends or the whole week. To copy to
other thermostats, select known source days and destination devices, review
their names and radio addresses, then confirm the copy into local drafts.
Every edit and copy stays local until **Save changed days**. The target/day list
shows exactly what will be submitted. **Discard all drafts** sends nothing.
Drafts survive telemetry updates and device selection within this card, but
are not persisted across a browser reload or dashboard navigation.

Only changed days are sent, one at a time, using the existing HA `text.set_value`
service and registry-resolved entities. The next day waits for a fresh command
sequence, radio acknowledgement and the expected reported profile. Progress
shows **Queued**, **Sending**, **Confirmed** or **Failed / unconfirmed**. A
connection loss, entity change, conflicting profile update or failure stops
the batch and keeps unconfirmed drafts. Avoid concurrent schedule writes from
other clients: firmware command sequences identify commands, not their callers.
Admission feedback has a 30-second timeout; accepted transfers may wait up to
two hours for radio credit/queue processing before the editor stops waiting.

**Stop remaining days** and navigating away stop further submissions; they
cannot retract a day already submitted. A failed two-frame day can leave a
partial profile on the thermostat: check its reported status and resend the
complete day to recover. HA accepting the service call alone is never labelled
as a confirmed save.

Unknown days are shown explicitly. The Cube cannot automatically read existing
profiles back from thermostats. You can create an explicit new constant day,
then edit or copy it; it becomes confirmed only after a successful save. Displayed
known profiles are the Cube's last learned/acknowledged cache, not a live readback.

## Development check

Serve the CUBe directory with a local HTTP server and open
`tests/dashboard-preview.html`. It uses sample data and mock services only:
maintenance actions cannot reach a real Cube. `tests/dashboard-tests.html`
contains browser-run regression tests for identity mapping, unknown states,
confirmation/cancellation and changing targets during a pending confirmation.
`tests/schedule-tests.html` checks profile validation, local drafts, copying,
sequential acknowledgement handling, conflicts, interruption and editor retention.
The preview simulates acknowledgement states using timers and never contacts MQTT.
`tests/device-panel-tests.html` covers rooms, unknown values, explicit target
application, configuration review, hidden/admin controls, directional partners,
draft preservation and drawer cleanup.

UI inspiration: [MassiPi's MAX! schedule card](https://github.com/MassiPi/MAX/blob/main/custom_components/max/frontend/max-schedule-card.js).
This editor uses the standalone firmware's MQTT entities rather than that
integration's `get_program` / `set_program` services.

The room-card/detail-drawer layout and DOM/order helpers are adapted from
[ma-schmitz/eq3_max](https://github.com/ma-schmitz/eq3_max), copyright 2026
ma-schmitz, under the [MIT license](LICENSE.eq3_max). The MQTT adapter uses this
firmware's discovered entities; the eq3_max integration is not required or installed.

References: [custom cards](https://developers.home-assistant.io/docs/frontend/custom-ui/custom-card/),
[Sections dashboards](https://www.home-assistant.io/dashboards/sections/).
